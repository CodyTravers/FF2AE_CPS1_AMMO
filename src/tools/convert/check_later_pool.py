#!/usr/bin/env python3
"""Check a later_assets.c with the shared palette pool and collision blocks (build_later_areas.py) against
one built before them: per area the layer pages, window pages, sprite palettes and collision cells expanded
from the indexes must equal the old arrays, and every other array must be the same.
usage: check_later_pool.py <old assets dir> <new assets dir>"""
import re
import sys


def arrays(path):
    src = open(path).read()
    out = {}
    for m in re.finditer(r'const (?:unsigned )?(?:short|char|long) (\w+)\[\w*(?: \* 16)?\]\s*=\s*\{(.*?)\};', src, re.S):
        out[m.group(1)] = [int(x.rstrip("UL"), 0) for x in re.findall(r'-?0x[0-9a-fA-F]+UL|-?0x[0-9a-fA-F]+|-?\d+', m.group(2))]
    return out


old, new = arrays(sys.argv[1] + "/later_assets.c"), arrays(sys.argv[2] + "/later_assets.c")
pals, blk = new["later_pals"], new["later_cell_blk"]
pal = lambda ix: [w for i in ix for w in pals[i * 16:i * 16 + 16]]
bad = 0
areas = sorted({int(m.group(1)) for n in old for m in [re.match(r'la(\d+)_', n)] if m})
for a in areas:
    p = f"la{a}"
    checks = [("pal_sc2", pal(new[p + "_pal_ix2"])), ("pal_sc3", pal(new[p + "_pal_ix3"])),
              ("winpal", pal(new[p + "_win_ix"])), ("pal_obj", pal(new[p + "_obj_ix"]))]
    n = len(old[p + "_cells"])
    checks.append(("cells", [blk[(b << 4) | (o & 15)] for o in range(n) for b in [new[p + "_cells_bix"][o >> 4]]]))
    for k, got in checks:
        if old[p + "_" + k] != got:
            print(f"area {a}: {k} differs ({len(old[p + '_' + k])} vs {len(got)} values)")
            bad += 1
gone = {f"la{a}_{k}" for a in areas for k in ("pal_sc2", "pal_sc3", "winpal", "pal_obj", "cells")}
for n in sorted(set(old) - gone):
    if old[n] != new.get(n):
        print(f"{n} differs")
        bad += 1
o_sz = sum(len(old[n]) for n in gone)
print(f"{len(areas)} areas, {len(pals) // 16} pooled palettes, {len(blk) // 16} collision blocks; "
      f"{'OK' if not bad else f'{bad} DIFFERENCES'}")
sys.exit(1 if bad else 0)
