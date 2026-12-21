#!/usr/bin/env python3
"""A model of one S-DSP voice of the SNES, enough to render FF2's samples as its sound driver
plays them: BRR source, pitch counter with 4-point interpolation, ADSR / GAIN envelope, the
driver's release on key-off. Output is dry and mono at 32 kHz (no echo, volume or pan).

A looped sample is decoded block by block as the S-DSP reads it: after the end block the voice
goes on at the loop block with the filter history (the last two output samples) of the pass just
played, so a loop whose first block uses filter 1-3 decodes differently on each pass until the
history settles (DSP_LOOP_REPEAT=1: the first pass's loop blocks repeated unchanged, for A/B).

Sources: the S-DSP's documented behaviour (pitch counter in 1/4096 source samples per output
sample, envelope rate periods, ADSR and GAIN modes, 11-bit envelope); the driver's pitch rule
and instrument layout as in tools/m5/pitch.py and capsnes_seq.py.

Approximations (documented, not copied):
  - interpolation: 4 taps weighted by a Gaussian of sigma 0.63 source samples (the DSP's own
    table is close to this: about 0.18 / 0.64 / 0.18 on whole positions);
  - the rate counter fires every `period` samples from key-on (the DSP's per-rate offsets are
    not modelled: under one period of timing difference);
  - release: the driver's release command (sequence byte $1D, value r) is taken as GAIN
    exponential decrease at rate r ($A0 | r) from the key-off; no release command = rate 31.

usage: snes_dsp.py aram <rom.sfc> <out.bin>     rebuild the driver ARAM from the ROM
       snes_dsp.py note <rom.sfc> <prog> <key> <gate s> <rel|-> <out.wav>
"""
import array
import math
import os
import sys
import wave

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import capsnes_seq as cs  # noqa: E402

FS = 32000
# FF2 (USA): the 65816's SPC upload streams (size, ARAM address, data; size 0 ends a stream)
UPLOADS = (0x28078, 0x28AB1, 0x299EA)
PERIOD = [0, 2048, 1536, 1280, 1024, 768, 640, 512, 384, 320, 256, 192, 160, 128, 96, 80, 64, 48,
          40, 32, 24, 20, 16, 12, 10, 8, 6, 5, 4, 3, 2, 1]


# the 65816's table of further uploads (3-byte pointers): entries 0-20 the song blocks,
# 21-23 voice sets (directory entries $25-$26, programs 37-38, sample data at $D070)
UPLOAD_TABLE = 0x28030
VOICE_SETS = (21, 22, 23)


def rom_offset(ptr):
    """File offset of a 65816 pointer in the upload table (LoROM, this dump's base)."""
    return ((ptr >> 16) & 0x7F) * 0x8000 + (ptr & 0x7FFF) - 0xB8000


def apply_upload(ram, rom, o):
    ram = bytearray(ram)
    while True:
        n = rom[o] | rom[o + 1] << 8
        a = rom[o + 2] | rom[o + 3] << 8
        if n == 0:
            break
        ram[a:a + n] = rom[o + 4:o + 4 + n]
        o += 4 + n
    return bytes(ram)


def voice_set(ram, rom, entry):
    t = UPLOAD_TABLE + 3 * entry
    return apply_upload(ram, rom, rom_offset(rom[t] | rom[t + 1] << 8 | rom[t + 2] << 16))


def aram_from_rom(rom):
    ram = bytearray(0x10000)
    for o in UPLOADS:
        while True:
            n = rom[o] | rom[o + 1] << 8
            a = rom[o + 2] | rom[o + 3] << 8
            if n == 0:
                break
            ram[a:a + n] = rom[o + 4:o + 4 + n]
            o += 4 + n
    return bytes(ram)


def pitch_ratio(ins, key):
    """Source samples per output sample at 32 kHz for a driver key (may be fractional)."""
    return 2 ** ((key - 96) / 12) * (ins['pitch_scale'] / 256) * 0x10B0 / 4096


PITCH_TABLE = 0x0CC2    # the driver's 13 semitone pitches (16-bit LE, C to the next C)


def driver_pitch(ram, ins, key, tune=0):
    """The DSP pitch register FF2's driver writes for a note (ARAM $0C22-$0CC1, entered at
    $0BD6 without vibrato or a global transpose): note = key + 1 (the sequence's 1-based note,
    capsnes_seq), tune the fraction byte. Before the DEC at $0C2F the note:fraction word is
    note:tune; after it, notes from $34 up get (note - $34) added to the fraction and notes
    under $13 get 2 * (note - $13) (a stretch); octave = (note * 2) / 24, semitone index =
    the remainder; the table entry plus (low byte of the step to the next entry) * fraction /
    256, doubled, shifted right by 8 - octave; times the instrument's 16-bit scale (high byte
    whole, low byte / 256); the low nibble cleared (AND #$F0 at $0CA4). Returns 0-$3FFF."""
    n = key & 0xFF          # (key + 1) after the DEC
    w = (n << 8) | (tune & 0xFF)
    if n >= 0x34:
        w += n - 0x34
    elif n < 0x13:
        w += (0xFF00 | ((2 * (n - 0x13)) & 0xFF)) - 0x10000
    w &= 0xFFFF
    hi, frac = w >> 8, w & 0xFF
    octave, idx = divmod((hi << 1) & 0xFF, 0x18)
    t0 = ram[PITCH_TABLE + idx] | ram[PITCH_TABLE + idx + 1] << 8
    t1 = ram[PITCH_TABLE + idx + 2] | ram[PITCH_TABLE + idx + 3] << 8
    v = (t0 + ((((t1 - t0) & 0xFF) * frac) >> 8)) & 0xFFFF
    v = (v << 1) & 0xFFFF
    v = v >> (8 - octave) if octave <= 8 else 0    # above octave 8 the loop wraps X: 0
    s = ins['pitch_scale'] & 0xFFFF
    p = (v * (s >> 8) + ((v * (s & 0xFF)) >> 8)) & 0xFFFF
    return (p & 0xFFF0) & 0x3FFF


def _brr_block(ram, a, p1, p2, out):
    """Decodes the 9-byte BRR block at a into out (16 samples) with the filter history p1, p2
    (the two previous output samples); returns the new history and the block's header."""
    hdr = ram[a]
    sh, flt = hdr >> 4, (hdr >> 2) & 3
    for i in range(16):
        byte = ram[a + 1 + (i >> 1)]
        nib = (byte >> 4) if not i & 1 else (byte & 15)
        if nib >= 8:
            nib -= 16
        s = (nib << sh) >> 1 if sh <= 12 else (-2048 if nib < 0 else 0)
        if flt == 1:
            s += p1 + ((-p1) >> 4)
        elif flt == 2:
            s += (p1 << 1) + ((-((p1 << 1) + p1)) >> 5) - p2 + (p2 >> 4)
        elif flt == 3:
            s += (p1 << 1) + ((-(p1 + (p1 << 2) + (p1 << 3))) >> 6) - p2 + (((p2 << 1) + p2) >> 4)
        s = max(-32768, min(32767, s))
        s = (s << 1) & 0xffff
        s = (s - 0x10000 if s >= 0x8000 else s) >> 1
        p2, p1 = p1, s
        out.append(s)
    return p1, p2, hdr


# looped sources decoded so far: (sample, loop, the sample's bytes) -> decoder state
_LOOP_CACHE = {}


def _looped_stream(ram, ins, need):
    """A looped sample as the S-DSP reads it: the blocks from the start to the end block, then
    from the loop block to the end block again and again, every block decoded with the filter
    history of the samples just before it (at a loop pass's first block: the last two samples
    of the previous pass). Decoded until at least `need` samples; returns (pcm, index of the
    last pass's start)."""
    end = ins['sample']
    for _ in range(4096):
        if ram[end] & 1 or end + 9 >= len(ram):
            break
        end += 9
    key = (ins['sample'], ins['loop'], bytes(ram[min(ins['sample'], ins['loop']):end + 9]))
    st = _LOOP_CACHE.get(key)
    if st is None:
        st = {'pcm': array.array('h'), 'p1': 0, 'p2': 0, 'a': ins['sample'], 'cur': 0,
              'last': None}
        _LOOP_CACHE[key] = st
    pcm, p1, p2, a = st['pcm'], st['p1'], st['p2'], st['a']
    # stop at a pass boundary with at least one loop pass decoded after the first pass
    while len(pcm) < need or a != ins['loop'] or not st['last']:
        p1, p2, hdr = _brr_block(ram, a, p1, p2, pcm)
        if hdr & 1:
            st['last'], st['cur'] = st['cur'], len(pcm)
            a = ins['loop']
        else:
            a += 9
    st.update(p1=p1, p2=p2, a=a)
    return pcm, st['last']


def _source(ram, ins, need=0):
    """(source samples as float, loop start index or None). A looped source is decoded pass by
    pass (_looped_stream) to at least `need` samples and its last pass is the body render()
    repeats past them; DSP_LOOP_REPEAT=1: the sample decoded once and its first pass's loop
    blocks repeated unchanged (the model before the pass-by-pass decode, for A/B)."""
    looped = ins['loop'] != ins['sample'] or _last_loop_flag(ram, ins['sample'])
    if looped and os.environ.get('DSP_LOOP_REPEAT') != '1':
        pcm, li = _looped_stream(ram, ins, need)
        return np.frombuffer(pcm.tobytes(), np.int16).astype(float), li
    pcm, _ = cs.brr_decode(ram, ins['sample'])
    li = (ins['loop'] - ins['sample']) // 9 * 16
    return np.asarray(pcm, float), (li if looped else None)


def _last_loop_flag(ram, start):
    a = start
    for _ in range(4096):
        if ram[a] & 1:
            return bool(ram[a] & 2)
        a += 9
    return False


def envelope(ins, n, gate_n, rel):
    """11-bit envelope (0..2047) for n output samples; key-off after gate_n samples."""
    a1, a2 = ins['adsr1'], ins['adsr2']
    env = 0
    out = np.zeros(n)
    use_adsr = bool(a1 & 0x80)
    ar, dr = a1 & 15, (a1 >> 4) & 7
    sl, sr = a2 >> 5, a2 & 31
    phase = 'attack' if use_adsr else 'gain'
    rr = 31 if rel is None else rel
    for i in range(n):
        if i == gate_n:
            phase = 'release'
        if phase == 'attack':
            rate = ar * 2 + 1
            if PERIOD[rate] and i % PERIOD[rate] == 0:
                env += 1024 if rate == 31 else 32
            if env >= 0x7E0:
                env = min(env, 0x7FF)
                phase = 'decay'
        elif phase == 'decay':
            rate = dr * 2 + 16
            if i % PERIOD[rate] == 0:
                env -= ((env - 1) >> 8) + 1
            if (env >> 8) == sl:
                phase = 'sustain'
        elif phase == 'sustain':
            if sr and i % PERIOD[sr] == 0:
                env -= ((env - 1) >> 8) + 1
        elif phase == 'gain':
            g = ins['gain']
            if g & 0x80:
                rate = g & 31
                if PERIOD[rate] and i % PERIOD[rate] == 0:
                    m = (g >> 5) & 3
                    if m == 0:
                        env -= 32
                    elif m == 1:
                        env -= ((env - 1) >> 8) + 1
                    elif m == 2:
                        env += 32
                    else:
                        env += 32 if env < 0x600 else 8
            else:
                env = (g & 0x7F) << 4
        else:  # release: GAIN exponential decrease at the driver's release rate
            if PERIOD[rr] and i % PERIOD[rr] == 0:
                env -= ((env - 1) >> 8) + 1
        env = max(0, min(0x7FF, env))
        out[i] = env
    return out


def driver_steps(ram, ins, keys):
    """driver_pitch for an array of float keys (key + tune / 256, portamento included): the
    integer part as the note, the fraction as the tune byte."""
    k = np.asarray(keys, float)
    base = np.floor(k).astype(np.int64)
    frac = np.clip(np.round((k - base) * 256).astype(np.int64), 0, 256)
    base, frac = base + (frac >> 8), frac & 0xFF
    out = np.zeros(len(k), np.int64)
    for kk, ff in set(zip(base.tolist(), frac.tolist())):
        out[(base == kk) & (frac == ff)] = driver_pitch(ram, ins, kk, ff)
    return out


def render(ram, ins, key, gate_s=None, rel=None, max_s=4.0, tail_db=-60.0, keys=None,
           pitch_reg=None, exact=False, tune=0):
    """One key-on: float array at 32 kHz (full scale 1.0 = 16-bit full scale).

    gate_s None = no key-off (the note rings to the sample's end or the envelope's floor).
    keys: per-output-sample key (float semitones) for legato and portamento; it overrides key
    and its length sets the render length. pitch_reg: the DSP pitch register (driver_pitch)
    in place of pitch_ratio's key rule. exact: the pitch register FF2's driver writes
    (driver_pitch of key and tune, or of each of keys) in place of pitch_ratio."""
    if keys is not None:
        n = len(keys)
        if exact:
            step = np.clip(driver_steps(ram, ins, keys), 1, 0x3FFF)
        else:
            step = (2 ** ((np.asarray(keys) - 96) / 12) * (ins['pitch_scale'] / 256) * 0x10B0)
            step = np.clip(step.astype(np.int64), 1, 0x3FFF)
        pos = np.concatenate([[0], np.cumsum(step)[:-1]]) if n else np.zeros(0, np.int64)
    else:
        n = int(max_s * FS)
        if pitch_reg is None and exact:
            pitch_reg = driver_pitch(ram, ins, int(key), tune)
        step = pitch_reg if pitch_reg is not None else int(pitch_ratio(ins, key) * 4096)
        step = max(1, min(0x3FFF, step))
        pos = np.arange(n, dtype=np.int64) * step
    if n == 0:
        return np.zeros(0)
    idx = pos >> 12
    frac = (pos & 0xFFF) / 4096.0
    src, li = _source(ram, ins, int(idx[-1]) + 4)
    if li is None:
        n = int(min(n, np.searchsorted(idx, len(src) - 1)))
        idx, frac = idx[:n], frac[:n]
        ext = np.concatenate([[0.0], src, np.zeros(4)])
    else:
        body = src[li:]
        reps = int(idx[-1] // max(1, len(body))) + 3 if n else 1
        reps = max(1, reps)
        ext = np.concatenate([[0.0], src, np.tile(body, reps), np.zeros(4)])
    y = np.zeros(n)
    wsum = np.zeros(n)
    sig = 0.63
    for d in (-1, 0, 1, 2):
        w = np.exp(-((d - frac) ** 2) / (2 * sig * sig))
        y += w * ext[idx + 1 + d]
        wsum += w
    y /= wsum
    gate_n = n + 1 if gate_s is None else int(gate_s * FS)
    env = envelope(ins, n, gate_n, rel)
    y = y * env / 2048.0 / 32768.0
    # cut where the envelope has fallen tail_db below its peak (looped sources ring forever)
    floor = env.max() * 10 ** (tail_db / 20)
    after = np.nonzero(env[int(np.argmax(env)):] < floor)[0]
    if len(after):
        y = y[:int(np.argmax(env)) + after[0]]
    return y


# FF2's echo unit as its driver sets it (DSP registers of every state read: stage 1 seg0 and the
# story's scenes A-F): EDL 3 (48 ms), EFB 64, FIR $0F-$7F, EVOL -64 / +64, MVOL 60 / 60
ECHO_EDL = 3
ECHO_EFB = 64
ECHO_FIR = (52, 51, 0, -39, -27, 1, -4, -21)
ECHO_EVOL = 64
ECHO_MVOL = 60


def echo_mono(y, tail_s=1.0):
    """y (32 kHz, the voices with echo on, at their volume) through the S-DSP's echo unit, the
    echo in phase with the dry sound: FF2's EVOL is -64 left, +64 right, so the echo cancels in
    a left + right sum while each ear hears it; this is one ear's sound with the pan removed.
    The buffer is written 512 * EDL samples before it is read; the FIR's first tap takes the
    oldest of its 8 samples; the buffer gets the input plus the FIR output * EFB / 128; the
    DSP's output is dry * MVOL / 128 + FIR output * EVOL / 128, returned here divided by
    MVOL / 128 (the dry sound at the level the other phrases are rendered at), with tail_s of
    echo after the input ends."""
    d = 512 * ECHO_EDL
    x = np.concatenate([np.asarray(y, float), np.zeros(int(tail_s * FS))])
    n = len(x)
    nb = -(-n // d)
    x = np.pad(x, (0, nb * d - n))
    buf = np.zeros(nb * d + d)            # buf[i + d] is written at sample i and read at i + d
    fir = np.zeros(nb * d)
    c = np.array(ECHO_FIR[::-1], float) / 128.0   # newest sample first in np.convolve's order
    for b in range(nb):
        lo = b * d
        rd = buf[lo:lo + d]                # written d samples earlier
        prev = buf[max(0, lo - 7):lo] if lo else np.zeros(0)
        seg = np.concatenate([np.zeros(7 - len(prev)), prev, rd])
        f = np.convolve(seg, c, 'valid')[:d]
        fir[lo:lo + d] = f
        buf[lo + d:lo + 2 * d] = x[lo:lo + d] + f * ECHO_EFB / 128.0
    out = x + fir * ECHO_EVOL / ECHO_MVOL
    return out[:n]


def write_wav(path, x, rate=FS):
    y = np.clip(np.asarray(x) * 32767, -32768, 32767).astype('<i2')
    with wave.open(path, 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(int(round(rate)))
        w.writeframes(y.tobytes())


def main():
    a = sys.argv[1:]
    rom = open(a[1], 'rb').read()
    ram = aram_from_rom(rom)
    if a[0] == 'aram':
        open(a[2], 'wb').write(ram)
    elif a[0] == 'note':
        ins = cs.instruments(ram, cs.locate(ram))[int(a[2])]
        rel = None if a[5] == '-' else int(a[5])
        y = render(ram, ins, float(a[3]), float(a[4]), rel)
        write_wav(a[6], y / max(1e-9, np.abs(y).max()) * 0.9)
        print(f'{len(y) / FS:.3f} s, peak {20 * math.log10(np.abs(y).max() + 1e-12):.1f} dBFS')


if __name__ == '__main__':
    main()
