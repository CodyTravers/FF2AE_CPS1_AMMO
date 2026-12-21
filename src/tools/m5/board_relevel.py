#!/usr/bin/env python3
"""OKI attenuation steps that bring each song's drum parts to FF2's balance on the CPS-1 board's
mix (milestone 5), from tools/m5/board_mix.py songs' work dir (each SNES voice's FM and OKI parts
rendered apart, FF2's voice shares). Every voice with an OKI part is lowered by whole OKI steps
(3 dB), never raised: each round, as tools/m5/level_fit.py iterates, a voice moves by
round((its share - FF2's share) / 3) on the shares the steps so far give, the OKI part through
the board's gain (board_gain.py) and its FM part (a voice on both kinds) unchanged. At most
MAX_STEPS. Prints the steps per song and the drum balance before and after (drum voices: OKI
only, against the voices on FM only), and writes <work>/relevel.json.

usage: board_relevel.py <board_mix work dir> [blocks...]
"""
import json
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import analyze as an  # noqa: E402
import board_gain as bg  # noqa: E402
import song_levels as sl  # noqa: E402

MAX_STEPS = 4
ROUNDS = 6


def energies(work, n, res):
    off = res['from_s']
    out = {}
    for v in res['voices']:
        e = {}
        for typ in ('fm', 'oki'):
            p = os.path.join(work, f's{n:02d}_v{v}_{typ}.wav')
            if os.path.exists(p):
                y, sr = an.load(p)
                y = y[int(off * sr):]
                e[typ] = sl.a_energy(bg.board_filter(y, sr) if typ == 'oki' else y, sr)
        out[v] = e
    return out


def solve(res, e):
    ff2 = {v: res['voices'][v]['ff2'] for v in e}
    steps = {v: 0 for v in e if e[v].get('oki', 0) > 0}   # a voice silent in the stretch keeps its level

    def tot(st):
        return {v: e[v].get('fm', 0.0) + e[v].get('oki', 0.0) * 10 ** (-0.3 * st.get(v, 0)) for v in e}
    for _ in range(ROUNDS):
        t = tot(steps)
        s = sum(t.values())
        moved = False
        for v in steps:
            d = 10 * np.log10(t[v] / s) - ff2[v]
            k = min(MAX_STEPS, max(0, steps[v] + int(round(d / 3.0))))
            moved |= k != steps[v]
            steps[v] = k
        if not moved:
            break
    t = tot(steps)
    s = sum(t.values())
    return steps, {v: 10 * np.log10(t[v] / s) - ff2[v] for v in e if t[v] > 0}


def balance(res, e, steps):
    kind = {v: res['voices'][v]['kind'] for v in e}
    dr = sum(e[v].get('oki', 0.0) * 10 ** (-0.3 * steps.get(v, 0)) for v in e if kind[v] == 'drum')
    pt = sum(e[v].get('fm', 0.0) for v in e if kind[v] == 'pitched')
    return 10 * np.log10(dr / pt) - res['ff2'] if dr > 0 and pt > 0 else float('nan')


def main():
    work = sys.argv[1]
    allres = json.load(open(os.path.join(work, 'board_mix.json')))
    blocks = [int(x) for x in sys.argv[2:]] or sorted(int(k) for k in allres)
    out = {}
    for n in blocks:
        res = allres[str(n)]
        e = energies(work, n, res)
        steps, after = solve(res, e)
        b0, b1 = balance(res, e, {}), balance(res, e, steps)
        out[n] = dict(steps=steps, before=b0, after=b1,
                      voice_after={v: round(float(d), 2) for v, d in after.items()})
        hot = {v: round(float(after[v]), 1) for v in steps}
        print(f'block {n:2d}: steps {steps}  drums against the rest, ours - FF2: {b0:+.1f} -> {b1:+.1f} dB'
              f'  voices with OKI after: {hot}', flush=True)
    json.dump(out, open(os.path.join(work, 'relevel.json'), 'w'), indent=1)


if __name__ == '__main__':
    main()
