#!/usr/bin/env python3
"""Plays FF2's effects over a song's OKI drums under a channel policy, at the write-log level
(tools/m5/drvmodel.py's log: "<s> o <byte>" OKI writes), for listening and counting.

Effects come from a sound-call log of the SNES game (tools/m5/sfx_log.lua: frame, routine,
A); each effect id plays its kit phrase (sfx_NN, or sfx_NN_vS for a voice effect with the set
the game loads). The song starts at the stage music's upload frame.

Policies:
  proposed  drums on OKI 0-2, effects on 3; a second effect takes 2, a third 1 (the drum sound
            there is cut and that channel's drums wait for their next hit after the effect);
            OKI 0 always stays with the drums; with 3, 2, 1 all busy with effects, a new
            effect replaces the oldest one of equal or lower priority (else it is dropped)
  single    effects on OKI 3 only; a new effect cuts the one playing
  steal     an effect takes OKI 3 if free, else the channel whose sound started first

usage: oki_policy.py <music writes.log> <kit dir> <sfx.tsv> <policy> <out log> [music frame]
       prints counts (drum hits lost, effects cut or dropped); renders with
       out/m5/bin/ymrender <out log> <kit oki.bin> <wav>
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import capsnes_seq as cs  # noqa: E402
import oki_conv as oc  # noqa: E402
import snes_dsp as sd  # noqa: E402

FPS = 60.0988          # SNES NTSC frame rate
FX_ATT = 0


def music_events(path):
    """OKI starts and stops of a write log: (t, 'start', ch, phrase, att) / (t, 'stop', mask)."""
    ev, pend, other = [], None, []
    for line in open(path):
        t, k, v = line.split()[:3]
        t = float(t)
        if k != 'o':
            other.append(line)
            continue
        b = int(v, 16)
        if pend is not None:
            ch = (b >> 4).bit_length() - 1
            ev.append((t, 'start', ch, pend, b & 15))
            pend = None
        elif b & 0x80:
            pend = b & 0x7F
        else:
            ev.append((t, 'stop', b >> 3))
    return ev, other


def effects(sfx_tsv, kit, music_frame, rom):
    ram = sd.aram_from_rom(rom)
    rows = [l.rstrip('\n').split('\t') for l in open(sfx_tsv)][1:]
    if music_frame is None:
        music_frame = next(int(f) for f, r, a in rows if r == 'music')
    out = []
    for f, r, a in rows:
        if r != 'sound':
            continue
        i = int(a, 16)
        name = f'sfx_{i:02d}'
        if i in oc.VOICE_SET_OF:
            name += f'_v{oc.VOICE_SET_OF[i]}'
        if name not in kit:
            continue
        h = cs.be16(ram, cs.FF2['song_list'] + 2 * i)
        out.append(dict(t=(int(f) - music_frame) / FPS, id=i, name=name, prio=ram[h]))
    return [e for e in out if e['t'] >= 0], music_frame


def simulate(mev, fx, kit, meta, policy):
    secs = {n: meta['phrases'][n]['secs'] for n in meta['phrases']}
    num2name = {v: k for k, v in kit.items()}
    holder = [None] * 4           # None = music, else the effect dict
    started = [-1.0] * 4          # start time of the channel's current sound
    timeline = sorted([(e[0], 0, e) for e in mev] + [(f['t'], 1, f) for f in fx], key=lambda x: (x[0], x[1]))
    out, lost, cut, dropped, played = [], 0, 0, 0, 0
    for t, kind, e in timeline:
        for c in range(4):
            if holder[c] is not None and t >= holder[c]['end']:
                holder[c] = None
        if kind == 0:
            if e[1] == 'stop':
                mask = e[2]
                mask &= ~sum(1 << c for c in range(4) if holder[c] is not None)
                if mask:
                    out.append((t, mask << 3))
                continue
            _, _, ch, ph, att = e
            if holder[ch] is not None:
                lost += 1
                continue
            out += [(t, 0x80 | ph), (t, (1 << ch) << 4 | att)]
            started[ch] = t
            continue
        f = dict(e, end=t + secs[e['name']])
        free = [c for c in (3, 2, 1) if holder[c] is None]
        if policy == 'single':
            c = 3
            if holder[3] is not None:
                cut += 1
        elif policy == 'steal':
            c = 3 if holder[3] is None else min(range(4), key=lambda k: started[k])
            if holder[c] is not None:
                cut += 1
        else:
            if free:
                c = free[0]
            else:
                cand = [k for k in (3, 2, 1) if holder[k]['prio'] <= f['prio']]
                if not cand:
                    dropped += 1
                    continue
                c = min(cand, key=lambda k: started[k])
                cut += 1
        out += [(t, (1 << c) << 3), (t, 0x80 | kit[f['name']]), (t, (1 << c) << 4 | FX_ATT)]
        holder[c] = f
        started[c] = t
        played += 1
    return out, dict(effects=len(fx), played=played, cut=cut, dropped=dropped, drum_hits_lost=lost)


def main():
    a = sys.argv[1:]
    kit = json.load(open(os.path.join(a[1], 'kit.json')))
    meta = json.load(open(os.path.join(a[1], 'kit_meta.json')))
    rom = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'rom', 'ff2.sfc'), 'rb').read()
    mev, other = music_events(a[0])
    fx, mf = effects(a[2], kit, int(a[5]) if len(a) > 5 else None, rom)
    out, stats = simulate(mev, fx, kit, meta, a[3])
    lines = other + [f'{t:.7f} o {b:02X}\n' for t, b in out]
    lines.sort(key=lambda l: float(l.split()[0]))
    open(a[4], 'w').writelines(lines)
    print(json.dumps(dict(policy=a[3], music_frame=mf, **stats)))


if __name__ == '__main__':
    main()
