#!/usr/bin/env python3
"""Matches an arr_auto-style arrangement's part levels to FF2's (milestone 5), iterating
tools/m5/song_levels.py's measurement: each SNES voice's A-weighted share of the mix on the SNES
(libgme solo, rendered once) against ours (driver model solo), and the attenuation change that
closes the gap, applied to the module's ATT (FM, 0.75 dB steps; voices without an entry start
from what arr_auto gave them) and OKI_ATT (3 dB steps; a voice with FM and OKI channels moves
both). FM_SHIFT is folded into ATT; an FM attenuation under 0 lifts every FM part instead
(a part at 0 cannot go louder) and every OKI part quieter by as much. Stops when every voice is within TOL dB, or after N rounds,
and rewrites the ATT / OKI_ATT / FM_SHIFT lines of the arr file.

Ours is on the CPS-1 board's mix (tools/m5/board_gain.py); --mame: MAME's mix.

usage: level_fit.py <spc> <song.json> <arr.py> <kit> <work> <seconds|loop> [from s] [--start]
                    [--rounds N] [--dry] [--mame]
"""
import importlib.util
import json
import os
import re
import subprocess
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import analyze as an  # noqa: E402
import arrange as ar  # noqa: E402
import board_gain as bg  # noqa: E402
import gme_solo  # noqa: E402
import song_levels as sl  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
TOL = 0.8


def srcs(c):
    return c['src'] if isinstance(c['src'], list) else [c['src']]


def main():
    a = sys.argv[1:]
    start = '--start' in a
    dry = '--dry' in a
    on_board = '--mame' not in a
    rounds = int(a[a.index('--rounds') + 1]) if '--rounds' in a else 4
    a = [x for i, x in enumerate(a) if x not in ('--start', '--dry', '--rounds', '--mame')
         and not (i > 0 and a[i - 1] == '--rounds')]
    spc, song_p, arr_p, kit, work = a[:5]
    os.makedirs(work, exist_ok=True)
    song = json.load(open(song_p))
    off = float(a[6]) if len(a) > 6 else 0.0
    if a[5] == 'loop':
        loop_t, end_t = ar.song_span(song)
        off = sl.tick_s(song, loop_t)
        secs = sl.tick_s(song, end_t) - off
    else:
        secs = float(a[5])
    sp = importlib.util.spec_from_file_location('arr', arr_p)
    mod = importlib.util.module_from_spec(sp)
    sp.loader.exec_module(mod)
    kitj = json.load(open(os.path.join(kit, 'kit.json')))
    meta = json.load(open(os.path.join(kit, 'kit_meta.json')))
    oki = os.path.join(work, 'oki.bin')
    with open(oki, 'wb') as f:
        for n in ('rcm_18.11c', 'rcm_19.12c'):
            f.write(open(os.path.join(kit, n), 'rb').read())
    # starting point: the FM attenuation arr_auto gives each voice, FM_SHIFT folded in
    mod.FM_SHIFT, shift0 = 0, getattr(mod, 'FM_SHIFT', 0)
    base = mod.make(song)
    master_steps = -round(getattr(mod, 'MASTER', 0.0) / 0.75)
    att = {}
    for c in base.CHANNELS:
        if c['type'] == 'fm' and not c.get('echo'):
            att[c['src']] = c['att'] - master_steps + shift0
    oki_att = dict(getattr(mod, 'OKI_ATT', {}))
    voices = sorted({v for c in base.CHANNELS for v in srcs(c)})
    snes = {}
    for v in voices:
        if start:
            x = gme_solo.render(spc, off + secs, [7 - v])[int(off * gme_solo.SR):]
        else:
            x = gme_solo.render(spc, secs, [7 - v])
        snes[v] = sl.a_energy(x, gme_solo.SR)
    ts = sum(snes.values())
    sdb = {v: 10 * np.log10(snes[v] / ts + 1e-12) for v in voices}
    for r in range(rounds + 1):
        mod.ATT, mod.OKI_ATT, mod.FM_SHIFT = dict(att), dict(oki_att), 0
        arr = mod.make(song)
        res = ar.build(song, arr, kitj, meta)
        sj = os.path.join(work, 'song.json')
        json.dump(ar.song_record(res), open(sj, 'w'))
        ours = {}
        for v in voices:
            idx = [i for i, c in enumerate(arr.CHANNELS) if v in srcs(c)]
            y, sr = bg.model_render(sj, oki, idx, lambda i: arr.CHANNELS[i]['type'] == 'oki',
                                    secs + off, work, f'solo{v}', on_board)
            ours[v] = sl.a_energy(y[int(off * sr):], sr)
        to = sum(ours.values())
        diff = {v: 10 * np.log10(ours[v] / to + 1e-12) - sdb[v] for v in voices}
        worst = max(abs(d) for d in diff.values())
        print(f'round {r}: ' + ', '.join(f'{v}:{diff[v]:+.1f}' for v in voices) + f'  (worst {worst:.1f} dB)', flush=True)
        if worst <= TOL or r == rounds:
            break
        for v in voices:
            d = diff[v]
            if abs(d) <= TOL / 2:
                continue
            kinds = {c['type'] for c in arr.CHANNELS if v in srcs(c) and not c.get('echo')}
            if 'fm' in kinds and v in att:
                att[v] += int(round(d / 0.75))
            if 'oki' in kinds and abs(d) >= 1.5:
                oki_att[v] = oki_att.get(v, 0) + int(round(d / 3.0)) or (1 if d > 0 else -1)
        low = min(att[v] + master_steps for v in att) if att else 0
        if low < 0:
            for v in att:
                att[v] -= low
            k = int(round(-low * 0.75 / 3.0))
            for v in {v for c in arr.CHANNELS if c['type'] == 'oki' for v in srcs(c)}:
                oki_att[v] = oki_att.get(v, 0) + k
    # ATT is stored before the master, FM_SHIFT 0 (arr_auto adds the master itself)
    out_att = {v: att[v] for v in sorted(att)}
    print('ATT =', out_att)
    print('OKI_ATT =', {v: oki_att[v] for v in sorted(oki_att) if oki_att[v]})
    if not dry:
        s = open(arr_p).read()
        s = re.sub(r'^ATT = .*$', f'ATT = {out_att}', s, count=1, flags=re.M)
        s = re.sub(r'^OKI_ATT = .*$', 'OKI_ATT = ' + str({v: oki_att[v] for v in sorted(oki_att) if oki_att[v]}),
                   s, count=1, flags=re.M)
        s = re.sub(r'^FM_SHIFT = .*$', 'FM_SHIFT = 0', s, count=1, flags=re.M)
        open(arr_p, 'w').write(s)
        print(f'wrote {arr_p}')


if __name__ == '__main__':
    main()
