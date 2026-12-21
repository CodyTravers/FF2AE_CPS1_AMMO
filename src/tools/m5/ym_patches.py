#!/usr/bin/env python3
"""Summarizes a YM2151/OKI write log (tools/m5/ym_tap.lua) as a timbre reference:
the distinct voice settings in use at key-on, per channel, with counts; OKI phrase use.

usage: ym_patches.py <log.tsv> [from frame] [to frame]
"""
import collections
import sys

CARRIERS = {0: [3], 1: [3], 2: [3], 3: [3], 4: [1, 3], 5: [1, 2, 3], 6: [1, 2, 3], 7: [0, 1, 2, 3]}
OPN = ['M1', 'M2', 'C1', 'C2']   # register order: +0 M1, +8 M2, +16 C1, +24 C2
# carrier op indexes above are in M1,C1,M2,C2 order; map to register order
ORDER = [0, 2, 1, 3]


def main():
    a = sys.argv[1:]
    lo = int(a[1]) if len(a) > 1 else 0
    hi = int(a[2]) if len(a) > 2 else 1 << 30
    regs = [0] * 256
    seen = collections.Counter()
    per_ch = collections.defaultdict(collections.Counter)
    oki = collections.Counter()
    oki_att = collections.Counter()
    pend = None
    lfo = collections.Counter()
    for line in open(a[0]):
        f, r, v = line.split()
        f = int(f)
        v = int(v, 16)
        if r == 'oki':
            if f < lo or f > hi:
                continue
            if pend is not None:
                oki[pend] += 1
                oki_att[(v >> 4, v & 15)] += 1
                pend = None
            elif v & 0x80:
                pend = v & 0x7f
            continue
        r = int(r, 16)
        regs[r] = v
        if r in (0x18, 0x19, 0x1b) and lo <= f <= hi:
            lfo[(r, v)] += 1
        if r == 0x08 and (v & 0x78) and lo <= f <= hi:
            ch = v & 7
            con = regs[0x20 + ch] & 7
            fb = (regs[0x20 + ch] >> 3) & 7
            ops = []
            car = {ORDER[c] for c in CARRIERS[con]}
            for op in range(4):
                s = op * 8 + ch
                tl = regs[0x60 + s] & 0x7f
                ops.append((regs[0x40 + s], None if op in car else tl, regs[0x80 + s],
                            regs[0xA0 + s], regs[0xC0 + s], regs[0xE0 + s]))
            key = (con, fb, tuple(ops), regs[0x38 + ch])
            seen[key] += 1
            per_ch[ch][key] += 1
    ids = {k: i for i, (k, _) in enumerate(seen.most_common())}
    for k, n in seen.most_common():
        con, fb, ops, pa = k
        print(f"P{ids[k]:02d} x{n:4d}  CON {con} FB {fb} PMS/AMS {pa:02X}")
        for op, o in enumerate(ops):
            dt1mul, tl, ksar, amd1r, dt2d2r, d1lrr = o
            print(f"     {OPN[op]} DT1 {(dt1mul >> 4) & 7} MUL {dt1mul & 15:2d} "
                  f"TL {'car' if tl is None else f'{tl:3d}'} KS {ksar >> 6} AR {ksar & 31:2d} "
                  f"AME {amd1r >> 7} D1R {amd1r & 31:2d} DT2 {dt2d2r >> 6} D2R {dt2d2r & 31:2d} "
                  f"D1L {d1lrr >> 4:2d} RR {d1lrr & 15:2d}")
    for ch in sorted(per_ch):
        print(f"ch{ch}: " + ", ".join(f"P{ids[k]:02d}x{n}" for k, n in per_ch[ch].most_common()))
    print("OKI phrases:", dict(sorted(oki.items())))
    print("OKI ch/att:", dict(sorted(oki_att.items())))
    print("LFO regs:", dict(lfo.most_common(10)))


if __name__ == '__main__':
    main()
