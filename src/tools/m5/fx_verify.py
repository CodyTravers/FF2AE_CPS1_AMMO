#!/usr/bin/env python3
"""Checks that every effect command reached the sound chips in a tools/m5/drv_check.lua log:
an OKI effect is its phrase started on OKI channel 1-3 (phrase byte $80 | n, then the channel
and attenuation byte) within FRAMES frames of the command; an FM effect is its first patch's
connection byte written to channel 7 or 6 ($20 + channel) and a key-on there in that window.
Each start found is used once.

usage: fx_verify.py <mame log> <sfx.json>
"""
import collections
import json
import sys

FRAMES = 4


def main():
    log = [line.rstrip('\n').split('\t') for line in open(sys.argv[1])]
    sfx = json.load(open(sys.argv[2]))
    cmds = [(int(f), int(v, 16)) for f, r, v in log if r == 'cmd']
    oki = []      # (frame, phrase, channel)
    ym = []       # (frame, reg, val)
    pend = None
    for f, r, v in log:
        f = int(f)
        if r == 'oki':
            b = int(v, 16)
            if pend is not None:
                m = b >> 4
                for ch in range(4):
                    if m == 1 << ch:
                        oki.append((f, pend, ch))
                pend = None
            elif b & 0x80:
                pend = b & 0x7F
        elif r not in ('cmd', 'bank'):
            ym.append((f, int(r, 16), int(v, 16)))
    used_o, used_f = set(), set()
    res = collections.Counter()
    missed = []
    for f, v in cmds:
        if not (0x80 <= v <= 0xEF):
            continue
        n = v - 0x80
        e = sfx[n] if n < len(sfx) else {'kind': None}
        if e['kind'] == 'oki':
            hit = next((i for i, (g, p, ch) in enumerate(oki) if f <= g <= f + FRAMES and p == e['phrase']
                        and ch >= 1 and i not in used_o), None)
            if hit is None:
                missed.append((f, n))
            else:
                used_o.add(hit)
                res['oki ch%d' % oki[hit][2]] += 1
        elif e['kind'] == 'fm':
            con = 0xC0 | bytes.fromhex(e['patches'][0])[0]
            hit = None
            for i, (g, reg, val) in enumerate(ym):
                if f <= g <= f + FRAMES and reg in (0x27, 0x26) and val == con and i not in used_f:
                    hw = reg - 0x20
                    if any(f <= g2 <= f + FRAMES + 2 and r2 == 0x08 and v2 == 0x78 | hw for g2, r2, v2 in ym[i:i + 400]):
                        hit = i
                        break
            if hit is None:
                missed.append((f, n))
            else:
                used_f.add(hit)
                res['fm ch%d' % (ym[hit][1] - 0x20)] += 1
        else:
            res['no entry'] += 1
    total = sum(1 for _, v in cmds if 0x80 <= v <= 0xEF)
    print(f'{total} effect commands: {dict(res)}; not found {len(missed)}: {missed[:20]}')
    return 1 if missed else 0


if __name__ == '__main__':
    sys.exit(main())
