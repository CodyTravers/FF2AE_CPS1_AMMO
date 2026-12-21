#!/usr/bin/env python3
"""Compares the real driver in MAME (tools/m5/drv_check.lua log) with the Python model
(tools/m5/drvmodel.py) for one song: the YM2151 register writes (timer registers left out) and
OKI writes in order, and the key-on times.

usage: drv_compare.py <mame log> <cmd frame> <next cmd frame or -> <songs.json> <entry> [seconds]
       entry: 0-based index into songs.json (the song command - 1)
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import drvmodel  # noqa: E402

FPS = 59.637
SKIP = {0x01, 0x0F, 0x10, 0x11, 0x14}


def mame_writes(path, f0, f1):
    out = []
    for line in open(path):
        f, r, v = line.split('\t')
        f = int(f)
        if f < f0 or (f1 is not None and f >= f1):
            continue
        if r in ('cmd', 'bank'):
            continue
        if r == 'oki':
            out.append((f / FPS, 'o', int(v, 16)))
        elif int(r, 16) not in SKIP:
            out.append((f / FPS, 'y', (int(r, 16), int(v, 16))))
    return out


def model_writes(song, secs):
    out = []
    for line in drvmodel.Model(song).run(secs):
        t, k, *rv = line.split()
        if k == 'o':
            out.append((float(t), 'o', int(rv[0], 16)))
        elif int(rv[0], 16) not in SKIP:
            out.append((float(t), 'y', (int(rv[0], 16), int(rv[1], 16))))
    return out


def main():
    a = sys.argv[1:]
    f0 = int(a[1])
    f1 = None if a[2] == '-' else int(a[2])
    song = json.load(open(a[3]))[int(a[4])]
    secs = float(a[5]) if len(a) > 5 else ((f1 - f0) / FPS if f1 else 60.0)
    # MAME's log is cut at the model's length, so the counts compare like for like
    mw = mame_writes(a[0], f0, f1 if f1 else f0 + int(secs * FPS))
    mdl = model_writes(song, secs)
    # a song started while another plays: MAME's first frame also holds the old song's last
    # writes; start where MAME's writes follow the model's first ones
    k = next((i for i in range(min(400, len(mw))) if [w[1:] for w in mw[i:i + 24]] == [w[1:] for w in mdl[:24]]), 0)
    if k:
        print(f'skipped {k} MAME writes before the song start')
    mw = mw[k:]
    # the model starts at the play command; MAME's first write after it marks that time
    t0m = mw[0][0] if mw else 0.0
    mw = [(t - t0m, k, v) for t, k, v in mw]
    n = min(len(mw), len(mdl))
    first = next((i for i in range(n) if mw[i][1:] != mdl[i][1:]), None)
    ko_m = [t for t, k, v in mw if k == 'y' and v[0] == 0x08 and v[1] & 0x78]
    ko_d = [t for t, k, v in mdl if k == 'y' and v[0] == 0x08 and v[1] & 0x78]
    k = min(len(ko_m), len(ko_d))
    drift = max((abs(x - y) for x, y in zip(ko_m[:k], ko_d[:k])), default=0.0)
    print(f"{song.get('name', '?')}: MAME {len(mw)} writes, model {len(mdl)} over {secs:.1f} s; "
          f"{'identical order over ' + str(n) if first is None else 'first difference at write ' + str(first)}"
          f"; key-ons {len(ko_m)} / {len(ko_d)}, largest time difference {drift * 1000:.0f} ms")
    if first is not None:
        for i in range(max(0, first - 3), min(n, first + 4)):
            print(f'  {i}: MAME {mw[i][1:]} model {mdl[i][1:]}')


if __name__ == '__main__':
    main()
