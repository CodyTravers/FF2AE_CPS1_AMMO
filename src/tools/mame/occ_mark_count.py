#!/usr/bin/env python3
"""Count the snapshots of an -DOCC_ALL -DOCC_MARK run (docs/m3_art.md, "Sprite priority") that show a magenta
pixel: an occluder pixel the street does not cover in that frame. usage: occ_mark_count.py <snap dir>"""
import os
import sys

import numpy as np
from PIL import Image

d = sys.argv[1]
names = sorted(n for n in os.listdir(d) if n.endswith(".png"))
hits = []
for n in names:
    a = np.asarray(Image.open(os.path.join(d, n)).convert("RGB")).astype(int)
    m = (a[:, :, 0] > 200) & (a[:, :, 1] < 60) & (a[:, :, 2] > 200)
    if m.any():
        ys, xs = np.nonzero(m)
        hits.append(n)
        print(f"{n}: {int(m.sum())} px, x {xs.min()}-{xs.max()}, y {ys.min()}-{ys.max()}")
print(f"{len(hits)} of {len(names)} snapshots with marker pixels")
