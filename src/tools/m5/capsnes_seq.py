#!/usr/bin/env python3
"""Decoder for the sequence format of Capcom's SNES sound driver (the one FF2 uses).

Input: a 64 KB image of the SPC700's RAM (ARAM) with a song in the driver's BGM slot
(tools/m5/romsongs.py: the driver ARAM rebuilt from the ROM, the song block at $0D20).
Output: a JSON event list per voice and a standard MIDI file.

Format reference: VGMTrans's CapcomSnes reader (zlib licence, read as documentation;
no code copied). Summary of the format as decoded here:
  song header: 8 big-endian voice pointers (the driver's BGM slot; a priority byte before it)
  byte >= $20: note, key = (b & $1F) (0 = rest), length index = b >> 5,
               length = 192 >> (7 - index) ticks (48 ticks a quarter note),
               dotted (one shot) x 1.5, triplet x 2/3;
               key number = key - 1 + 12 * octave + (24 if octave-up)
  $00 triplet toggle, $01 slur toggle, $02 dotted next note, $03 2-octave-up toggle,
  $04 a note attribute byte (octave-up $08, triplet $20, slur $40),
  $05 tempo (16-bit BE), $06 gate rate n/256, $07 volume, $08 program, $09 octave,
  $0A global transpose, $0B transpose, $0C tuning (s8 / 256 semitone), $0D portamento,
  $0E-$11 repeat slot 1-4 (count, BE dest; count 0 at rest = loop forever),
  $12-$15 repeat break slot 1-4 (attributes, BE dest; taken on the last pass),
  $16 goto (BE dest), $17 end, $18 pan (s8), $19 master volume, $1A LFO (type, amount),
  $1B echo parameters (2 bytes), $1C echo on/off, $1D release rate, $1E/$1F no-op.
Tempo: ticks per second = 62.5 * tempo / 256 (the driver adds tempo to an 8.8 accumulator
every 16 ms).

usage: capsnes_seq.py <aram.bin> <out prefix> [--header $XXXX] [--pitch prog:semitones,...]
(--pitch: sounding pitch of each program over the driver key, from tools/m5/pitch.py)
"""
import json
import math
import struct
import sys

PPQN = 48
VOL_TABLE_LEN = 17


# FF2's driver (USA ROM): ARAM addresses of its song-effect list, background music slot
# (priority byte, then the 8 voice pointers), instrument table and sample directory.
FF2 = {'song_list': 0x18A2, 'bgm_slot': 0x0D1F, 'instr_table': 0x29A4, 'dir': 0x2900,
       'vol_table': 0x0BAF}   # 17-point volume curve (index = volume >> 3)


def locate(ram):
    return dict(FF2)


def vol_v2(ram, v):
    """Amplitude 0-1 of a voice volume byte, interpolated on the driver's own curve."""
    tab = ram[FF2['vol_table']:FF2['vol_table'] + VOL_TABLE_LEN]
    if v >= 0x80:
        return tab[16] / 255.0
    i, f = v >> 3, ((v & 7) << 5) | 0x1f
    lo, hi = tab[i], tab[i + 1]
    return (lo + (((hi - lo) * f) >> 8)) / 255.0


def be16(ram, a):
    return (ram[a] << 8) | ram[a + 1]


def parse_track(ram, start, max_ticks):
    """Walks one voice; returns events with absolute ticks, loop tick, end tick."""
    ev = []
    pc, t = start, 0
    attr = 0          # octave bits 0-2, octave-up $08, dotted $10, triplet $20, slur $40
    gate = 0
    rep = [0, 0, 0, 0]
    visited = {}      # pc -> tick, to find the loop point of a goto / infinite repeat
    loop_tick = None
    steps = 0
    while t < max_ticks and steps < 200000:
        steps += 1
        if pc not in visited:
            visited[pc] = t
        b = ram[pc]
        here = pc
        pc += 1
        if b >= 0x20:
            key = b & 0x1f
            li = b >> 5
            ln = 192 >> (7 - li)
            if attr & 0x10:
                ln = ln + ln // 2
                attr &= ~0x10
            elif attr & 0x20:
                ln = ln * 2 // 3
            if key == 0:
                ev.append({'t': t, 'k': 'rest', 'len': ln, 'pc': here})
            else:
                k = key - 1 + 12 * (attr & 7) + (24 if attr & 0x08 else 0)
                slur = bool(attr & 0x40)
                g = ln if (slur or gate == 0) else max(1, (ln * gate + 0x80) >> 8)
                ev.append({'t': t, 'k': 'note', 'key': k, 'len': ln, 'gate': g, 'slur': slur,
                           'pc': here})
            t += ln
            continue
        if b == 0x00:
            attr ^= 0x20
        elif b == 0x01:
            attr ^= 0x40
            ev.append({'t': t, 'k': 'slur', 'on': bool(attr & 0x40)})
        elif b == 0x02:
            attr |= 0x10
        elif b == 0x03:
            attr ^= 0x08
        elif b == 0x04:
            a = ram[pc]; pc += 1
            attr = (attr & ~(0x08 | 0x20 | 0x40)) | a
            ev.append({'t': t, 'k': 'attr', 'v': a})
        elif b == 0x05:
            ev.append({'t': t, 'k': 'tempo', 'v': be16(ram, pc)}); pc += 2
        elif b == 0x06:
            gate = ram[pc]; pc += 1
            ev.append({'t': t, 'k': 'gate', 'v': gate})
        elif b == 0x07:
            ev.append({'t': t, 'k': 'vol', 'v': ram[pc], 'amp': vol_v2(ram, ram[pc])}); pc += 1
        elif b == 0x08:
            ev.append({'t': t, 'k': 'prog', 'v': ram[pc]}); pc += 1
        elif b == 0x09:
            attr = (attr & ~7) | (ram[pc] & 7); pc += 1
        elif b == 0x0a:
            ev.append({'t': t, 'k': 'gtrans', 'v': struct.unpack('b', ram[pc:pc + 1])[0]}); pc += 1
        elif b == 0x0b:
            ev.append({'t': t, 'k': 'trans', 'v': struct.unpack('b', ram[pc:pc + 1])[0]}); pc += 1
        elif b == 0x0c:
            ev.append({'t': t, 'k': 'tune', 'v': struct.unpack('b', ram[pc:pc + 1])[0]}); pc += 1
        elif b == 0x0d:
            ev.append({'t': t, 'k': 'porta', 'v': ram[pc]}); pc += 1
        elif 0x0e <= b <= 0x11:
            s = b - 0x0e
            n, dest = ram[pc], be16(ram, pc + 1); pc += 3
            if n == 0 and rep[s] == 0:
                loop_tick = visited.get(dest)
                ev.append({'t': t, 'k': 'loop', 'to_tick': loop_tick})
                break
            if rep[s] == 0:
                rep[s] = n
                pc = dest
            else:
                rep[s] -= 1
                if rep[s] != 0:
                    pc = dest
        elif 0x12 <= b <= 0x15:
            s = b - 0x12
            a, dest = ram[pc], be16(ram, pc + 1); pc += 3
            if rep[s] == 1:
                rep[s] = 0
                attr = (attr & ~(0x08 | 0x20 | 0x40)) | a
                pc = dest
        elif b == 0x16:
            dest = be16(ram, pc); pc += 2
            if dest in visited:
                loop_tick = visited[dest]
                ev.append({'t': t, 'k': 'loop', 'to_tick': loop_tick})
                break
            pc = dest
        elif b == 0x17:
            ev.append({'t': t, 'k': 'end'})
            break
        elif b == 0x18:
            ev.append({'t': t, 'k': 'pan', 'v': struct.unpack('b', ram[pc:pc + 1])[0]}); pc += 1
        elif b == 0x19:
            ev.append({'t': t, 'k': 'mvol', 'v': ram[pc]}); pc += 1
        elif b == 0x1a:
            ev.append({'t': t, 'k': 'lfo', 'type': ram[pc], 'v': ram[pc + 1]}); pc += 2
        elif b == 0x1b:
            ev.append({'t': t, 'k': 'echoparam', 'v': [ram[pc], ram[pc + 1]]}); pc += 2
        elif b == 0x1c:
            ev.append({'t': t, 'k': 'echo', 'v': ram[pc]}); pc += 1
        elif b == 0x1d:
            ev.append({'t': t, 'k': 'release', 'v': ram[pc]}); pc += 1
        elif b in (0x1e, 0x1f):
            pass
    return {'start': start, 'events': ev, 'end_tick': t, 'loop_tick': loop_tick}


def instruments(ram, info):
    """Instrument table: 6 bytes each (SRCN, ADSR1, ADSR2, GAIN, pitch scale BE)."""
    out = {}
    base, d = info.get('instr_table'), info.get('dir')
    if base is None or d is None:
        return out
    for i in range(128):
        a = base + 6 * i
        if a + 6 > 0x10000:
            break
        srcn, a1, a2, g = ram[a:a + 4]
        ps = struct.unpack('>h', ram[a + 4:a + 6])[0]
        if srcn >= 0x80 or (a1 == 0 and g == 0):
            continue
        start, loop = struct.unpack_from('<HH', ram, d + 4 * srcn)
        out[i] = {'srcn': srcn, 'adsr1': a1, 'adsr2': a2, 'gain': g, 'pitch_scale': ps,
                  'sample': start, 'loop': loop}
    return out


def brr_decode(ram, start):
    """Decodes one BRR sample; returns (pcm list, the end block's loop flag: 2 looped, 0 one-shot)."""
    pcm, p1, p2 = [], 0, 0
    a = start
    loop_idx = None
    for _ in range(4096):
        hdr = ram[a]
        sh, flt = hdr >> 4, (hdr >> 2) & 3
        end, lp = hdr & 1, hdr & 2
        for i in range(16):
            byte = ram[a + 1 + i // 2]
            n = (byte >> 4) if i % 2 == 0 else (byte & 15)
            if n >= 8:
                n -= 16
            s = (n << sh) >> 1 if sh <= 12 else (-2048 if n < 0 else 0)
            if flt == 1:
                s += p1 + ((-p1) >> 4)
            elif flt == 2:
                s += (p1 << 1) + ((-((p1 << 1) + p1)) >> 5) - p2 + (p2 >> 4)
            elif flt == 3:
                s += (p1 << 1) + ((-(p1 + (p1 << 2) + (p1 << 3))) >> 6) - p2 + (((p2 << 1) + p2) >> 4)
            s = max(-32768, min(32767, s))
            s = ((s << 1) & 0xffff)
            s = s - 0x10000 if s >= 0x8000 else s
            s >>= 1
            p2, p1 = p1, s
            pcm.append(s)
        a += 9
        if end:
            break
    return pcm, lp


def write_midi(path, tracks, tempo_events, pitch_fix, loops_ticks):
    """Format-1 MIDI; pitch_fix(program) -> semitone offset added to the driver key."""
    def vlq(n):
        b = [n & 0x7f]
        n >>= 7
        while n:
            b.append(0x80 | (n & 0x7f))
            n >>= 7
        return bytes(reversed(b))

    chunks = []
    tr0 = []
    for t, v in tempo_events:
        bpm = 62.5 * v / 256 * 60 / PPQN
        us = int(60e6 / bpm)
        tr0.append((t, b'\xff\x51\x03' + us.to_bytes(3, 'big')))
    chunks.append(tr0)
    for ch, tr in enumerate(tracks):
        evs = []
        prog = 0
        trans = 0
        for e in tr:
            if e['k'] == 'prog':
                prog = e['v']
                evs.append((e['t'], 1, bytes([0xc0 | ch, prog & 0x7f])))
            elif e['k'] == 'trans':
                trans = e['v']
            elif e['k'] == 'vol':
                evs.append((e['t'], 1, bytes([0xb0 | ch, 7, min(127, int(e['amp'] * 127))])))
            elif e['k'] == 'pan':
                evs.append((e['t'], 1, bytes([0xb0 | ch, 10, max(0, min(127, 64 + e['v'] // 2))])))
            elif e['k'] == 'note':
                n = e['key'] + trans + pitch_fix(prog)
                n = max(0, min(127, int(round(n))))
                evs.append((e['t'], 2, bytes([0x90 | ch, n, 100])))
                evs.append((e['t'] + e['gate'], 0, bytes([0x80 | ch, n, 0])))
        evs.sort(key=lambda x: (x[0], x[1]))
        chunks.append([(t, d) for t, _, d in evs])
    with open(path, 'wb') as f:
        f.write(b'MThd' + struct.pack('>IHHH', 6, 1, len(chunks), PPQN))
        for c in chunks:
            body = b''
            last = 0
            for t, d in sorted(c, key=lambda x: x[0]):
                body += vlq(t - last) + d
                last = t
            body += vlq(0) + b'\xff\x2f\x00'
            f.write(b'MTrk' + struct.pack('>I', len(body)) + body)


def main():
    a = sys.argv[1:]
    ram = open(a[0], 'rb').read()
    prefix = a[1]
    loops = 2
    header = None
    if '--header' in a:
        header = int(a[a.index('--header') + 1].lstrip('$'), 16)
    if '--loops' in a:
        loops = int(a[a.index('--loops') + 1])
    info = locate(ram)
    if header is None:
        header = info['bgm_slot'] + 1
    ptrs = [be16(ram, header + 2 * i) for i in range(8)]
    max_ticks = 48 * 4 * 400
    tracks = []
    for i, p in enumerate(ptrs):
        if p == 0:
            tracks.append(None)
            continue
        tracks.append(parse_track(ram, p, max_ticks))
    ins = instruments(ram, info)
    used = sorted({e['v'] for tr in tracks if tr for e in tr['events'] if e['k'] == 'prog'})
    out = {'info': info, 'header': header, 'pointers': ptrs, 'tracks': tracks,
           'instruments': {str(k): v for k, v in ins.items()}, 'used_programs': used}
    json.dump(out, open(prefix + '.json', 'w'), indent=0)
    pitch = {}
    if '--pitch' in a:
        pitch = {int(k): int(v) for k, v in
                 (kv.split(':') for kv in a[a.index('--pitch') + 1].split(','))}
    tempos = sorted({(e['t'], e['v']) for tr in tracks if tr for e in tr['events']
                     if e['k'] == 'tempo'})
    write_midi(prefix + '.mid', [tr['events'] if tr else [] for tr in tracks], tempos,
               lambda p: pitch.get(p, 0), None)
    for i, tr in enumerate(tracks):
        if not tr:
            continue
        notes = [e for e in tr['events'] if e['k'] == 'note']
        progs = sorted({e['v'] for e in tr['events'] if e['k'] == 'prog'})
        keys = [e['key'] for e in notes]
        print(f"voice {i}: ${tr['start']:04X} notes {len(notes)} end {tr['end_tick']} "
              f"loop {tr['loop_tick']} progs {progs} keys {min(keys) if keys else '-'}-"
              f"{max(keys) if keys else '-'}")
    tempos = sorted({(e['t'], e['v']) for tr in tracks if tr for e in tr['events']
                     if e['k'] == 'tempo'})
    print('info', {k: hex(v) for k, v in info.items()}, 'header', hex(header))
    print('tempo events', tempos[:8])


if __name__ == '__main__':
    main()
