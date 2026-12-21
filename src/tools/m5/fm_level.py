#!/usr/bin/env python3
"""Level of YM2151 patches against each other (milestone 5): renders each at the same notes
on ymfm (tools/m5/fmfit.render_fm) and reports the A-weighted RMS over the gates, so an
arrangement that swaps a patch can keep its channel's level (attenuation in 0.75 dB steps).

usage: fm_level.py <name>:<name>@<midi>,<midi>... [...]   (names from patches.py / patches_fit.py)
       prints the second patch's level over the first and the attenuation that matches it
"""
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fmfit  # noqa: E402
from patches import P  # noqa: E402

try:
    from patches_fit import P as PF  # noqa: E402
    P = dict(P, **PF)
except ImportError:
    pass


def a_weight(f):
    f2 = f * f
    ra = (12194 ** 2 * f2 * f2) / ((f2 + 20.6 ** 2) * np.sqrt((f2 + 107.7 ** 2) * (f2 + 737.9 ** 2)) * (f2 + 12194 ** 2))
    return ra * 10 ** (2.0 / 20)


def level(name, midis, gate=0.4):
    p = P[name]
    pd = dict(con=p['con'], fb=p['fb'], ops=[{k: o[k] for k in fmfit.OPKEYS} for o in p['ops']])
    notes = [dict(midi=m, gate=gate) for m in midis]
    rows = fmfit.render_fm([pd], notes)[0]
    e = []
    for y in rows:
        y = y[:int(gate * fmfit.YSR)]
        X = np.abs(np.fft.rfft(y)) ** 2
        f = np.fft.rfftfreq(len(y), 1 / fmfit.YSR)
        e.append(float((X * a_weight(np.maximum(f, 1)) ** 2).sum()) / len(y) ** 2)
    return 10 * math.log10(np.mean(e) + 1e-20)


def main():
    for arg in sys.argv[1:]:
        names, ms = arg.split('@')
        a, b = names.split(':')
        midis = [float(m) for m in ms.split(',')]
        la, lb = level(a, midis), level(b, midis)
        d = lb - la
        print(f'{b} over {a} at {midis}: {d:+.1f} dB -> attenuation {round(d / 0.75):+d} steps')


if __name__ == '__main__':
    main()
