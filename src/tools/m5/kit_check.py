#!/usr/bin/env python3
"""Driver data that plays every phrase of an OKI kit once, in kit order, on OKI channel 0 at
attenuation 0, each followed by a gap: for checking the kit alone on the real driver (MAME or a
board). Writes song.json like arrange.py, and cue.json (phrase, start s).

usage: kit_check.py <kit dir> <out dir> [first phrase] [last phrase] [gap s]
"""
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arrange  # noqa: E402
from patches import P  # noqa: E402

TICK = 64 * (1024 - 131) / 3579545     # the driver's update at tempo $0100: one tick each


def main():
    a = sys.argv[1:]
    kit = json.load(open(os.path.join(a[0], 'kit.json')))
    meta = json.load(open(os.path.join(a[0], 'kit_meta.json')))['phrases']
    out = a[1]
    lo = int(a[2]) if len(a) > 2 else 1
    hi = int(a[3]) if len(a) > 3 else max(kit.values())
    gap = float(a[4]) if len(a) > 4 else 0.35
    names = sorted((v, k) for k, v in kit.items() if lo <= v <= hi)
    hits, t, cue = [], 2, []
    for num, name in names:
        ln = math.ceil((meta[name]['secs'] + gap) / TICK)
        hits.append(dict(t=t, phrase=num, att=0, midi=36, len=ln, gate=ln))
        cue.append(dict(name=name, phrase=num, start=round(t * TICK, 4), secs=meta[name]['secs']))
        t += ln
    end = t + 60
    res = dict(patches=[arrange.patch_bytes(P['fm_tom'])], pnames=['fm_tom'], init=[],
               chans=[(2, 0, arrange.stream_oki(hits, 0, end))], tempo=0x100)
    os.makedirs(out, exist_ok=True)
    json.dump(arrange.song_record(res), open(os.path.join(out, 'song.json'), 'w'))
    json.dump(dict(tick=TICK, cue=cue, end=round(end * TICK, 3)), open(os.path.join(out, 'cue.json'), 'w'),
              indent=1)
    print(f'{len(cue)} phrases, {end * TICK:.1f} s, {math.ceil(end * TICK * 59.637) + 120} frames')


if __name__ == '__main__':
    main()
