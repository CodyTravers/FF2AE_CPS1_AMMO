#!/usr/bin/env python3
"""Checks a MAME render of tools/m5/kit_check.py's song against the kit: for each phrase, finds
it at its cue time (the first onset fixes the offset), and reports the measured length (to
48 dB under its peak), peak level, and the best correlation (over +-15 ms of alignment) of its
20 ms envelope (5 ms for phrases under 0.15 s) with the phrase's own decoded WAV.

usage: kit_verify.py <render.wav> <kit dir> <check dir>
"""
import json
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import oki  # noqa: E402


def env10(x, sr, w=0.01):
    h = int(sr * w)
    n = len(x) // h
    return np.sqrt(np.mean(x[:n * h].reshape(n, h) ** 2, axis=1))


def main():
    a = sys.argv[1:]
    x, sr = oki.load_wav(a[0])
    cue = json.load(open(os.path.join(a[2], 'cue.json')))['cue']
    e = env10(x, sr)
    on = int(np.argmax(e > e.max() * 10 ** (-40 / 20)))
    off = on * 0.01 - cue[0]['start']
    bad = 0
    for c in cue:
        s0 = int((c['start'] + off - 0.02) * sr)
        s1 = int((c['start'] + off + c['secs'] + 0.25) * sr)
        seg = x[s0:s1]
        ref, rsr = oki.load_wav(os.path.join(a[1], 'wav', c['name'] + '.wav'))
        es = env10(seg, sr)
        pk = es.max()
        above = np.nonzero(es > pk * 10 ** (-48 / 20))[0]
        ln = (above[-1] - above[0] + 1) * 0.01 if len(above) else 0
        w = 0.02 if len(ref) > 0.15 * rsr else 0.005
        er20 = env10(ref, rsr, w)
        best = 0.0
        for lag in range(-int(0.015 * sr), int(0.015 * sr) + 1, int(0.0025 * sr)):
            a0 = int((c['start'] + off) * sr) + lag
            e20 = env10(x[a0:a0 + len(ref) * sr // rsr], sr, w)
            k = min(len(e20), len(er20))
            if k > 2 and np.std(e20[:k]) > 0 and np.std(er20[:k]) > 0:
                best = max(best, np.corrcoef(e20[:k], er20[:k])[0, 1])
        flag = '' if best > 0.9 and abs(ln - c['secs']) < 0.06 + 0.1 * c['secs'] else '  <-- check'
        bad += bool(flag)
        print(f"{c['phrase']:3d} {c['name']:14s} len {ln:5.2f} s (kit {c['secs']:5.2f}) "
              f"peak {20 * np.log10(np.abs(seg).max() + 1e-9):6.1f} dBFS env corr {best:5.3f}{flag}")
    print(f'offset {off:.3f} s, {len(cue)} phrases, {bad} to check')


if __name__ == '__main__':
    main()
