#!/usr/bin/env python3
"""FF2's unpitched sounds for the CPS-1 OKI kit, rendered at build time from a local FF2 ROM
(the sample bytes are never committed).

Every note of the 21 song blocks and of the effect list is scanned (program, key with the
voice's transpose, gate and release in seconds at the song's tempo). Then:
  - drums with body and hits (programs 13, 21, 22, 23): one phrase per (program, key) as the
    S-DSP plays it (tools/m5/snes_dsp.py: pitch, ADSR, the key's usual gate and release),
    keys with under MIN_NOTES notes folded onto the nearest kept key;
  - cymbal-like sounds: the hats are round 2's synthesized pair (tools/m5/oki.py, as in A3b);
    the crash (program 27) is FF2's own sample, one phrase per key the songs play it at
    (plan_crash: crash_<key>), converted with a windowed-sinc resampler (to_oki_sinc) and the
    beam ADPCM encoder; program 25 (a 20 ms noise tick) is noise shaped to its own render
    (SYNTH);
  - effects: one phrase per effect of the effect list, every voice of it rendered (notes,
    program changes, volume, portamento; LFO not modelled) and mixed, per voice set where it
    uses programs 37-38; a note without a release command releases at the instrument's GAIN
    rate, each voice stops at its end event, a pitched note above the OKI band is lowered by
    octaves (render_sfx); effects built only from pitched instruments (FM_SFX) are left to the
    driver's YM2151 sequences.
Every render plays at the pitch register FF2's driver writes (snes_dsp.driver_pitch).
Each phrase is band-limited to 3.7 kHz, resampled to the OKI rate (7575.76 Hz, pin 7 high),
cut 48 dB under its peak, normalized and ADPCM-encoded; kit.json maps names to phrase numbers
and keeps each phrase's gain (dB) so the arranger can restore relative levels.

usage: oki_conv.py plan <rom.sfc>                  phrase list, lengths, sizes (no files)
       oki_conv.py kit <rom.sfc> <out dir> [--no-sfx] [--wav32]
                   [--with-fm-sfx]   (also the FM effects as OKI phrases: audition kits only)
                   [--no-drum-rel24] (drum notes without a release command at the key's own
                                      phrase; by default they get <phrase>_r24, released at
                                      rate 24 as FF2 does: plan_drums)
       M5_CRASH_TILT_DB=<dB>: the crashes with a gain rising as (f / 3.7 kHz)^2 to <dB> at the
       band edge (audition kits; default 0, FF2's spectrum unchanged)
"""
import collections
import json
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import capsnes_seq as cs  # noqa: E402
import catalog as ct  # noqa: E402
import oki  # noqa: E402
import snes_dsp as sd  # noqa: E402

CONVERT = (13, 21, 22, 23)
NAMES = {13: 'hit13', 21: 'kick', 22: 'snare', 23: 'tom'}
MIN_NOTES = 5
VOICE_PROGS = (37, 38)  # loaded per voice set (snes_dsp.VOICE_SETS)
# effects played as YM2151 sequences by the driver (built only from pitched instruments), as
# (effect, voice set or None for any)
# (OKI phrases instead: effect 57, the stomper's hit and a thrown item's: its YM2151 version was
# 1.5 times as bright as FF2's below 3.7 kHz, a shrill ping on the hit; effects 48-51 (set 21's
# program 38): FF2's sound rises and falls with each note (the sample's own movement), which
# one held YM2151 note does not do (envelope correlation 0.05-0.24 against 0.73-0.92 for the
# phrase))
FM_SFX = {(12, None), (13, None), (14, None), (63, None), (64, None), (65, None),
          (66, None), (73, None)}
# the voice set the game has loaded when it plays each voice effect (65816: the story's
# sound dispatcher at $80:BE36 loads $25 (set 21) before sounds $30-$33, $3A-$3B and $47,
# $26 (set 22) before $44-$45, $27 (set 23) before $48; the ending loads $25 before $31
# ($80:AE1B) and $27 before its $48 beats ($80:AEA8); area $0A loads $26 at its start
# ($80:D561) and plays $44 ($80:D571)); other set versions are never heard
VOICE_SET_OF = {48: 21, 49: 21, 50: 21, 51: 21, 68: 22, 69: 22, 71: 21, 72: 23}
REL_GAIN = 24           # GAIN $B8 (exponential decrease, rate 24): every FF2 instrument's GAIN byte
TICK_S = 0.016          # the driver's update (ticks per second = 62.5 * tempo / 256)
MAX_SFX_S = 6.0         # longest effect render (FF2's longest OKI effects: 69 4.6 s, 72 3.6 s)
# effects with FF2's echo in the phrase (snes_dsp.echo_mono: the echo one ear hears; FF2's left and
# right echo volumes have opposite signs, so a left + right sum, and so a mono player, cancels it):
# the story's laugh (49) and thunder (72). M5_ECHO_SFX=<n,...> builds another set ('' none). The
# voices of 51 of the 56 OKI effects turn the echo on ($1C 1); not 3, 5, 16, 60, 71. Against libgme
# with the two echo volumes made equal, the 10 ms envelope (dB) correlation goes from 0.69 to 0.94
# (49) and from 0.80 to 0.89 (72) with the echo.
ECHO_SFX = tuple(int(v) for v in os.environ.get('M5_ECHO_SFX', '49,72').split(',') if v.strip())
ECHO_TAIL_S = 1.0       # echo rendered after the effect's last sound (the -48 dB cut ends it sooner)
# phrases encoded by oki.encode_beam (beam width): the story's voice effects
BEAM_SFX = (49, 71, 72)
BEAM = 64


HAT_OPEN_GATE = 0.06    # program 24: a gate under this is the closed hat, else the open one


def phrase_for(meta, prog, key, gate_s, rel=-1):
    """Kit phrase name for an unpitched song note (meta: kit_meta.json), or None. rel: the
    note's release command (None: none; a kit with _r24 phrases, the default, then gives its _r24
    phrase)."""
    if prog in CONVERT:
        if rel is None and f'{prog}:{key}:r24' in meta['fold']:
            return meta['fold'][f'{prog}:{key}:r24']
        return meta['fold'].get(f'{prog}:{key}')
    if prog == 24:
        return 'hat_c' if gate_s < HAT_OPEN_GATE else 'hat_o'
    if prog == 25:
        return 'tick25'
    if prog == CRASH_PROG:
        own = {int(k.split(':')[1]): v for k, v in meta['fold'].items()
               if k.startswith(f'{CRASH_PROG}:') and k.count(':') == 1}
        return own[min(own, key=lambda q: (abs(q - key), q))] if own else None
    return None


def phrase_att(meta, name, ref_db=None):
    """OKI attenuation steps (about 3 dB) that restore a phrase's level relative to the
    loudest converted drum phrase (each phrase is normalized when encoded)."""
    ph = meta['phrases']
    if ref_db is None:
        ref_db = max(v['gain_db'] for v in ph.values() if v['kind'] == 'ff2' and 'key' in v)
    if ph[name]['kind'] == 'synth' and 'key' not in ph[name]:
        return 0
    return max(0, round((ref_db - ph[name]['gain_db']) / 3.0))


def tempo_map(tracks):
    ev = sorted({(e['t'], e['v']) for tr in tracks if tr for e in tr['events'] if e['k'] == 'tempo'})
    return ev or [(0, 0x200)]


def secs(tmap, t):
    """Seconds at tick t for a list of (tick, tempo)."""
    s, last_t, tempo = 0.0, 0, tmap[0][1]
    for tt, v in tmap:
        if tt > t:
            break
        s += (tt - last_t) * 256 / (62.5 * tempo)
        last_t, tempo = tt, v
    return s + (t - last_t) * 256 / (62.5 * tempo)


def tracks_of(ram, header, max_ticks):
    out = []
    for v in range(8):
        p = cs.be16(ram, header + 2 * v)
        if p < 0x200:
            out.append(None)
            continue
        try:
            out.append(cs.parse_track(ram, p, max_ticks))
        except IndexError:
            out.append(None)
    return out


def song_gtrans(tracks):
    """The song's global transpose ($0A) as sorted (tick, value): FF2's driver adds it to every
    voice, the drums included (songs 3, 5 and 15)."""
    return sorted({(e['t'], e['v']) for tr in tracks if tr for e in tr['events'] if e['k'] == 'gtrans'})


def notes(tracks, tmap, gtrans=()):
    """Per voice: notes with program, key (+ transpose, + the global transpose), times in
    seconds, release, volume, portamento rate (semitones per second) and tuning."""
    res = []
    for v, tr in enumerate(tracks):
        if not tr:
            continue
        prog = rel = None
        trans = tune = 0
        amp = 1.0
        porta = 0
        for e in tr['events']:
            k = e['k']
            if k == 'prog':
                prog = e['v']
            elif k == 'release':
                rel = e['v']
            elif k == 'trans':
                trans = e['v']
            elif k == 'tune':
                tune = e['v']
            elif k == 'vol':
                amp = e['amp']
            elif k == 'porta':
                porta = (((2 * e['v']) & 255) >> 2) / 64 / TICK_S
            elif k == 'note' and prog is not None:
                t0 = secs(tmap, e['t'])
                gv = 0
                for gt, val in gtrans:
                    if gt <= e['t']:
                        gv = val
                res.append(dict(voice=v, prog=prog, key=e['key'] + trans + gv, t=t0,
                                gate=secs(tmap, e['t'] + e['gate']) - t0,
                                len=secs(tmap, e['t'] + e['len']) - t0, rel=rel, amp=amp,
                                porta=porta, tune=tune, slur=e['slur']))
    return res


def scan(ram, rom):
    """{'songs': {i: notes}, 'sfx': {i: notes}} for every song block and effect."""
    songs, sfx = {}, {}
    for i, (_, blk) in enumerate(ct.songs_from_rom(rom)):
        r = bytearray(ram)
        r[0x0D20:0x0D20 + len(blk)] = blk
        trs = tracks_of(bytes(r), 0x0D20, 48 * 4 * 200)
        songs[i] = notes(trs, tempo_map(trs), song_gtrans(trs))
    for i in range(128):
        h = cs.be16(ram, cs.FF2['song_list'] + 2 * i)
        if h == 0:
            continue
        if not (0x1900 <= h < 0x2900):
            break
        trs = tracks_of(ram, h + 1, 48 * 4 * 16)
        tm = tempo_map(trs)
        sfx[i] = notes(trs, tm)
        ends = voice_ends(trs, tm)
        for n in sfx[i]:
            n['vend'] = ends.get(n['voice'])
    return dict(songs=songs, sfx=sfx)


def voice_ends(tracks, tmap):
    """{voice: seconds of its end event}: FF2's driver hands an effect's voice back to the
    music there, which cuts the sound (libgme solo renders of effects 5, 7, 16, 67: the sound
    stops within 20 ms of it)."""
    return {v: secs(tmap, tr['events'][-1]['t']) for v, tr in enumerate(tracks)
            if tr and tr['events'] and tr['events'][-1]['k'] == 'end'}


def plan_drums(sc, rel24=False):
    """(prog, key) phrases for the converted song drums and the key folding map.

    rel24: also a phrase per kept key for its notes without a release command ($1D), released
    at the instrument's GAIN rate (24, as FF2's driver does: sfx_release) where that render
    differs from the key's phrase; named <phrase>_r24, folded as 'prog:key:r24'. The other
    phrases are unchanged."""
    by = collections.defaultdict(list)
    for ns in sc['songs'].values():
        for n in ns:
            if n['prog'] in CONVERT:
                by[(n['prog'], n['key'])].append(n)
    phrases, fold = {}, {}
    for p in CONVERT:
        keys = {k: len(v) for (pp, k), v in by.items() if pp == p}
        if not keys:
            continue
        kept = sorted(k for k, c in keys.items() if c >= MIN_NOTES) or [max(keys, key=keys.get)]
        for k in keys:
            fold[(p, k)] = min(kept, key=lambda q: (abs(q - k), q))
        for k in kept:
            ns = [n for kk in keys if fold[(p, kk)] == k for n in by[(p, kk)]]
            own = by[(p, k)]
            rel = collections.Counter(n['rel'] for n in own).most_common(1)[0][0]
            gates = sorted(n['gate'] for n in own if n['rel'] == rel)
            tune = collections.Counter(n['tune'] for n in own).most_common(1)[0][0]
            phrases[f'{NAMES[p]}_{k}'] = dict(prog=p, key=k, tune=tune, gate=gates[len(gates) // 2],
                                              rel=rel, notes=len(ns))
            free = [n for n in ns if n['rel'] is None]
            if rel24 and free:
                g = sorted(n['gate'] for n in free)
                phrases[f'{NAMES[p]}_{k}_r24'] = dict(prog=p, key=k, tune=tune, gate=g[len(g) // 2],
                                                      rel=REL_GAIN, notes=len(free),
                                                      base=f'{NAMES[p]}_{k}')
    return phrases, fold


def plan_crash(sc):
    """FF2's crash (program 27, sample $1B): one phrase per key the songs play it at, named
    crash_<key>, each that key's note: its most common release (a note without a release
    command releases at the instrument's GAIN rate, REL_GAIN, as FF2's driver does), the median
    gate of the key's notes with that release and their most common tune. Returns
    {name: phrase} (prog, key, tune, gate, rel, notes)."""
    by = collections.defaultdict(list)
    for ns in sc['songs'].values():
        for n in ns:
            if n['prog'] == CRASH_PROG:
                by[n['key']].append(dict(n, rel=REL_GAIN if n['rel'] is None else n['rel']))
    out = {}
    for k, own in sorted(by.items()):
        rel = collections.Counter(n['rel'] for n in own).most_common(1)[0][0]
        gates = sorted(n['gate'] for n in own if n['rel'] == rel)
        tune = collections.Counter(n['tune'] for n in own).most_common(1)[0][0]
        out[f'crash_{k}'] = dict(prog=CRASH_PROG, key=k, tune=tune, gate=gates[len(gates) // 2],
                                 rel=rel, notes=len(own))
    return out


CRASH_PROG = 27     # FF2's crash (sample $1B): one phrase per key (plan_crash)
SYNTH = {   # name: (prog, key, gate s, release) of the render each is shaped after
    'tick25': (25, 62, 0.11, None),
}
CRASH_TILT_DB = float(os.environ.get('M5_CRASH_TILT_DB', '0') or 0)
SINC_FC = 3600.0        # to_oki_sinc: the low-pass's -6 dB point (Hz)
SINC_HALF = 256         # taps each side at 32 kHz (Kaiser window, beta 8.6: about -90 dB stop band)
SINC_BETA = 8.6


def render_voice(ram, ins, vn, max_s):
    """One sequence voice (32 kHz): a key-on at each note that does not follow a slurred one,
    legato notes change only the pitch, a new key-on cuts the previous sound; portamento moves
    the pitch toward each new key at the driver's rate every 16 ms update."""
    n_all = int(max_s * sd.FS)
    out = np.zeros(n_all)
    upd = int(TICK_S * sd.FS)
    segs, cur = [], []
    for i, n in enumerate(vn):
        if cur and not (vn[i - 1]['slur'] and n['prog'] == cur[0]['prog']):
            segs.append(cur)
            cur = []
        cur.append(n)
    if cur:
        segs.append(cur)
    pitch = None
    for si, seg in enumerate(segs):
        t0 = seg[0]['t']
        t_end = segs[si + 1][0]['t'] if si + 1 < len(segs) else max_s
        a0, a1 = int(t0 * sd.FS), min(n_all, int(t_end * sd.FS))
        if a1 <= a0 or seg[0]['prog'] not in ins:
            continue
        m = a1 - a0
        keys = np.zeros(m)
        amp = np.zeros(m)
        for j, n in enumerate(seg):
            s0 = int(n['t'] * sd.FS) - a0
            s1 = int(seg[j + 1]['t'] * sd.FS) - a0 if j + 1 < len(seg) else m
            target = n['key'] + n['tune'] / 256
            amp[s0:s1] = n['amp']
            for f in range(s0, s1, upd):
                if pitch is None or not n['porta']:
                    pitch = target
                elif pitch < target:
                    pitch = min(target, pitch + n['porta'] * TICK_S)
                else:
                    pitch = max(target, pitch - n['porta'] * TICK_S)
                keys[f:min(s1, f + upd)] = pitch
        last = seg[-1]
        gate = last['t'] + last['gate'] - t0
        y = sd.render(ram, ins[seg[0]['prog']], None, gate, last['rel'], keys=keys, exact=True)
        out[a0:a0 + len(y)] += y * amp[:len(y)]
    return out


def sfx_release(ins, n):
    """An effect note's release rate: its $1D value, else the instrument's GAIN byte when that
    is an exponential decrease ($B8 for every FF2 instrument: rate 24). Against libgme solo
    renders of every OKI effect, rate 24 for the notes without $1D matches the envelopes
    (correlation 0.90-1.00 against 0.51-0.62 with rate 31 on effects 5, 7, 16; none worse
    than 0.95)."""
    if n['rel'] is not None:
        return n['rel']
    g = ins[n['prog']]['gain'] if n['prog'] in ins else 0
    return g & 31 if (g >> 5) == 5 else None


def oki_band_key(ram, ins, n):
    """The key a looped (pitched) program's note is played at in an OKI phrase: lowered by
    octaves while its fundamental is above the OKI band (3.7 kHz); effect 56's program 9 ping
    at key 94 sounds 7.5 kHz and would be filtered out whole."""
    p = n['prog']
    if p not in ins or not cs.brr_decode(ram, ins[p]['sample'])[1]:
        return n['key']
    import fmfit
    try:
        off = fmfit.sounding_offset(ram, ins[p])
    except TypeError:          # no period found in the loop (a noise loop): no pitch to move
        return n['key']
    key = n['key']
    while 440 * 2 ** ((key + off - 69) / 12) > OKI_BAND_HZ:
        key -= 12
    return key


OKI_BAND_HZ = 3700.0
END_FADE_S = 0.005      # the cut at a voice's end event


def render_sfx(ram, ins, ns, max_s=MAX_SFX_S):
    """All voices of one effect mixed (32 kHz), trimmed after the last sound. Each voice is
    cut at its end event (vend), notes without a release take the instrument's GAIN rate, and
    pitched notes above the OKI band are lowered by octaves."""
    by_v = collections.defaultdict(list)
    for n in ns:
        by_v[n['voice']].append(dict(n, rel=sfx_release(ins, n), key=oki_band_key(ram, ins, n)))
    out = np.zeros(int(max_s * sd.FS))
    for vn in by_v.values():
        y = render_voice(ram, ins, vn, max_s)
        if vn[0].get('vend') is not None:
            a = int(vn[0]['vend'] * sd.FS)
            f = int(END_FADE_S * sd.FS)
            if a < len(y):
                y[a:a + f] *= np.linspace(1, 0, len(y[a:a + f]))
                y[a + f:] = 0
        out += y
    nz = np.nonzero(np.abs(out) > 1e-5)[0]
    return out[:nz[-1] + 1] if len(nz) else out[:0]


def to_oki(y, last=False):
    """32 kHz render -> OKI rate, band-limited, tail cut, normalized; returns (x, gain dB).
    The tail is cut where the 10 ms RMS first falls 48 dB under the peak, or with last (the
    effects: some have silent gaps between their notes, effect 69's from 2.6 s) where it falls
    under it for good."""
    x = oki.to_oki_rate(y, sd.FS)
    if len(x) < 8 or np.abs(x).max() < 1e-6:
        return None, None
    if last:
        h = int(oki.RATE * 0.01)
        e = np.sqrt(np.mean(x[:len(x) // h * h].reshape(-1, h) ** 2, axis=1))
        above = np.nonzero(e >= e.max() * 10 ** (-48.0 / 20))[0]
        x = x[:(above[-1] + 1) * h].copy()
        k = min(len(x), int(0.01 * oki.RATE))
        x[-k:] *= np.linspace(1, 0, k)
    else:
        x = oki.trim_tail(x, -48.0, 0.01)
    pk = np.abs(x).max()
    return x / pk * 0.95, 20 * math.log10(pk / 0.95)


def to_oki_sinc(y, sr=None, tilt_db=0.0):
    """32 kHz render -> OKI rate through a Kaiser-windowed sinc low-pass evaluated at each
    output instant (linear phase, no FFT wrap-around, transition about 3.45-3.79 kHz), then
    tilt_db (a gain rising as (f / 3.7 kHz)^2 to tilt_db at the band edge, 0 = none), the tail
    cut 48 dB under the peak and normalized; returns (x, gain dB) as to_oki."""
    sr = sr or sd.FS
    y = np.asarray(y, float)
    r = sr / oki.RATE
    n = int(len(y) / r)
    t = np.arange(n) * r
    j = np.arange(-SINC_HALF, SINC_HALF + 1)
    w = np.kaiser(2 * SINC_HALF + 1, SINC_BETA)[SINC_HALF:]
    yp = np.concatenate([np.zeros(SINC_HALF + 1), y, np.zeros(SINC_HALF + 2)])
    x = np.zeros(n)
    c = 2 * SINC_FC / sr
    for a in range(0, n, 2048):
        tt = t[a:a + 2048]
        i0 = np.floor(tt).astype(int)
        u = (tt - i0)[:, None] - j[None, :]
        h = c * np.sinc(c * u) * np.interp(np.abs(u), np.arange(SINC_HALF + 1), w, right=0)
        x[a:a + 2048] = (h * yp[i0[:, None] + j[None, :] + SINC_HALF + 1]).sum(axis=1)
    if tilt_db:
        X = np.fft.rfft(np.pad(x, (0, n)))
        f = np.fft.rfftfreq(2 * n, 1 / oki.RATE)
        x = np.fft.irfft(X * 10 ** (tilt_db / 20 * np.clip(f / OKI_BAND_HZ, 0, 1) ** 2), 2 * n)[:n]
    if len(x) < 8 or np.abs(x).max() < 1e-6:
        return None, None
    x = oki.trim_tail(x, -48.0, 0.01)
    pk = np.abs(x).max()
    return x / pk * 0.95, 20 * math.log10(pk / 0.95)


def shaped(y):
    """Noise with the render's spectrum below the OKI Nyquist (1/6 octave smoothed) and its
    10 ms envelope (oki.crash_shaped)."""
    y = np.pad(y, (0, max(0, int(0.1 * sd.FS) - len(y))))   # its smoothing needs 10 x 10 ms
    path = os.path.join(os.environ.get('TMPDIR', '/tmp'), f'oki_conv_ref_{os.getpid()}.wav')
    sd.write_wav(path, y / max(1e-9, np.abs(y).max()) * 0.9)
    try:
        return oki.crash_shaped(path)
    finally:
        os.remove(path)


def build(rom, out=None, sfx=True, wav32=False, fm_sfx=False, rel24=True):
    ram = sd.aram_from_rom(rom)
    ins = cs.instruments(ram, cs.locate(ram))
    sc = scan(ram, rom)
    drums, fold = plan_drums(sc, rel24)
    items = []   # (name, kind, oki float array, gain dB, info)
    fold24 = {}
    for name, d in sorted(drums.items(), key=lambda kv: (kv[1]['prog'], kv[1]['key'], 'base' in kv[1])):
        reg = sd.driver_pitch(ram, ins[d['prog']], d['key'], d['tune'])
        y = sd.render(ram, ins[d['prog']], d['key'], d['gate'], d['rel'], pitch_reg=reg)
        x, g = to_oki(y)
        if 'base' in d:
            bx = next(it[2] for it in items if it[0] == d['base'])
            if len(bx) == len(x) and np.allclose(bx, x, atol=1e-4):
                continue   # releases before its sample ends: same phrase as the key's own
            fold24[d['base']] = name
            d = {k: v for k, v in d.items() if k != 'base'}
        items.append((name, 'ff2', x, g, dict(d, pitch_reg=reg, rate=32000 * reg / 4096), y))
    crashes = plan_crash(sc)
    for name, d in crashes.items():
        reg = sd.driver_pitch(ram, ins[d['prog']], d['key'], d['tune'])
        y = sd.render(ram, ins[d['prog']], d['key'], d['gate'], d['rel'], pitch_reg=reg)
        x, g = to_oki_sinc(y, tilt_db=CRASH_TILT_DB)
        items.append((name, 'ff2', x, g, dict(d, beam=BEAM, pitch_reg=reg, rate=32000 * reg / 4096,
                                              **({'tilt_db': CRASH_TILT_DB} if CRASH_TILT_DB else {})),
                      y))
    for name, (p, k, gate, rel) in SYNTH.items():
        y = sd.render(ram, ins[p], k, gate, rel, exact=True)
        x = shaped(y)
        g = 20 * math.log10(np.abs(oki.to_oki_rate(y, sd.FS)).max() / 0.95)
        items.append((name, 'synth', x, g, dict(prog=p, key=k, gate=gate, rel=rel,
                                                 rate=32000 * sd.driver_pitch(ram, ins[p], k) / 4096), y))
    for name in ('hat_c', 'hat_o'):
        x = oki.norm(oki.decimate(oki.KIT[name]()), 0.95)
        items.append((name, 'synth', x, 0.0, dict(prog=24, note='round 2 (A3b)'), None))
    skipped = []
    if sfx:
        sets = [(None, ram, ins)]
        for e in sd.VOICE_SETS:
            r = sd.voice_set(ram, rom, e)
            sets.append((e, r, cs.instruments(r, cs.locate(r))))
        for i, ns in sorted(sc['sfx'].items()):
            progs = sorted({n['prog'] for n in ns})
            for e, r, ii in sets:
                if not ns or any(p not in ii for p in progs):
                    continue
                if e is not None and not any(p in VOICE_PROGS for p in progs):
                    continue
                if e is None and any(p in VOICE_PROGS for p in progs):
                    continue
                if (not fm_sfx and ((i, None) in FM_SFX or (i, e) in FM_SFX)) or \
                        (e is not None and VOICE_SET_OF.get(i, e) != e):
                    continue
                y = render_sfx(r, ii, ns)
                if i in ECHO_SFX:
                    y = sd.echo_mono(y, ECHO_TAIL_S)
                x, g = to_oki(y, last=True)
                if x is None:
                    skipped.append((i, e, 'silent'))
                    continue
                name = f'sfx_{i:02d}' + (f'_v{e}' if e is not None else '')
                items.append((name, 'ff2', x, g, dict(progs=progs, notes=len(ns),
                                                      **({'echo': 1} if i in ECHO_SFX else {}),
                                                      **({'beam': BEAM} if i in BEAM_SFX else {})), y))
            if not any(n.startswith(f'sfx_{i:02d}') for n, *_r in items):
                skipped.append((i, 'fm' if (i, None) in FM_SFX or (i, 21) in FM_SFX else progs))
    datas = [oki.encode(x, info.get('beam', 0)) for _, _, x, _, info, _ in items]
    total = 0x400 + sum(len(d) for d in datas)
    if out:
        os.makedirs(os.path.join(out, 'wav'), exist_ok=True)
        rom_img, used = oki.build_rom(datas)
        open(os.path.join(out, 'rcm_18.11c'), 'wb').write(rom_img[:0x20000])
        open(os.path.join(out, 'rcm_19.12c'), 'wb').write(rom_img[0x20000:])
        kit = {n: i + 1 for i, (n, *_r) in enumerate(items)}
        meta = {n: dict(kind=kd, gain_db=round(g, 2), bytes=len(d), secs=round(len(x) / oki.RATE, 3),
                        **{k: v for k, v in info.items() if k != 'rate'},
                        **({'snes_rate': round(info['rate'])} if 'rate' in info else {}))
                for (n, kd, x, g, info, _), d in zip(items, datas)}
        json.dump(kit, open(os.path.join(out, 'kit.json'), 'w'), indent=1)
        fm = {f'{p}:{k}': f'{NAMES[p]}_{v}' for (p, k), v in fold.items()}
        fm.update({f"{d['prog']}:{d['key']}": n for n, d in crashes.items()})
        fm.update({f'{p}:{k}:r24': fold24[f'{NAMES[p]}_{v}'] for (p, k), v in fold.items()
                   if f'{NAMES[p]}_{v}' in fold24})
        json.dump(dict(phrases=meta, fold=fm,
                       skipped=skipped), open(os.path.join(out, 'kit_meta.json'), 'w'), indent=1)
        for (n, _, x, _, _, y), d in zip(items, datas):
            oki.write_wav(os.path.join(out, 'wav', n + '.wav'), oki.decode(d))
            if wav32 and y is not None:
                sd.write_wav(os.path.join(out, 'wav', n + '_snes32k.wav'),
                             y / max(1e-9, np.abs(y).max()) * 0.9)
        keep = {n + '.wav' for n, *_r in items} | {n + '_snes32k.wav' for n, *_r in items}
        for f in os.listdir(os.path.join(out, 'wav')):
            if f not in keep:
                os.remove(os.path.join(out, 'wav', f))   # a previous build's phrases
        print(f'{len(items)} phrases, {used} of {len(rom_img)} bytes -> {out}')
    return items, datas, fold, skipped, total


def main():
    a = sys.argv[1:]
    rom = open(a[1], 'rb').read()
    if a[0] == 'plan':
        items, datas, fold, skipped, total = build(rom, None, '--no-sfx' not in a)
        groups = collections.defaultdict(lambda: [0, 0, 0.0])
        for (n, kd, x, g, info, _), d in zip(items, datas):
            grp = n.split('_')[0] if not n.startswith('sfx') else 'sfx'
            groups[grp][0] += 1
            groups[grp][1] += len(d)
            groups[grp][2] += len(x) / oki.RATE
            r = info.get('rate')
            print(f"{n:14s} {kd:5s} {len(x) / oki.RATE:6.3f} s {len(d):6d} B gain {g:+6.1f} dB "
                  + (f"SNES src {r:7.0f} Hz " if r else '')
                  + ' '.join(f'{k}={v}' for k, v in info.items() if k not in ('rate', 'prog')))
        for k, (c, b, s) in groups.items():
            print(f'group {k:8s} {c:3d} phrases {b:7d} B {s:6.2f} s')
        print('folded keys:', {f'{p}:{k}': v for (p, k), v in fold.items() if k != v})
        print('skipped effects:', skipped)
        print(f'total {len(items)} phrases, {total} bytes of 262144 (incl. 1 KB table)')
    elif a[0] == 'kit':
        build(rom, a[2], '--no-sfx' not in a, '--wav32' in a, '--with-fm-sfx' in a,
              '--no-drum-rel24' not in a)


if __name__ == '__main__':
    main()
