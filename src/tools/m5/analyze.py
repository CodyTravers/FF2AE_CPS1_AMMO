#!/usr/bin/env python3
"""Level and spectrum check of WAVs for the milestone 5 mix: peak, clipped samples, RMS,
A-weighted RMS (dBFS), crest factor, and the energy share of 6 bands.

usage: analyze.py <wav> [<wav>...] [--from s] [--to s]
"""
import sys
import wave

import numpy as np

BANDS = [(20, 120), (120, 400), (400, 1200), (1200, 3500), (3500, 8000), (8000, 20000)]


def load(path):
    with wave.open(path) as w:
        n, ch, sw, sr = w.getnframes(), w.getnchannels(), w.getsampwidth(), w.getframerate()
        raw = w.readframes(n)
    x = np.frombuffer(raw, dtype='<i2' if sw == 2 else '<i4').astype(float)
    x /= 32768.0 if sw == 2 else 2147483648.0
    x = x.reshape(-1, ch).mean(axis=1) if ch > 1 else x
    return x, sr


def a_weight(f):
    f2 = f * f
    ra = (12194 ** 2 * f2 * f2) / ((f2 + 20.6 ** 2) * np.sqrt((f2 + 107.7 ** 2) * (f2 + 737.9 ** 2))
                                    * (f2 + 12194 ** 2))
    return ra * 10 ** (2.0 / 20)


def db(v):
    return 20 * np.log10(max(v, 1e-9))


def main():
    a = sys.argv[1:]
    t0 = float(a[a.index('--from') + 1]) if '--from' in a else 0
    t1 = float(a[a.index('--to') + 1]) if '--to' in a else None
    files = [x for i, x in enumerate(a) if not x.startswith('--') and (i == 0 or not a[i - 1].startswith('--'))]
    print(f"{'file':40s} {'peak':>6s} {'clip':>5s} {'rms':>6s} {'actv':>6s} {'A-rms':>6s} {'crest':>5s}  bands % "
          + ' '.join(f'{lo}-{hi}' for lo, hi in BANDS))
    for p in files:
        x, sr = load(p)
        x = x[int(t0 * sr): int(t1 * sr) if t1 else None]
        peak = np.max(np.abs(x))
        clip = int(np.sum(np.abs(x) >= 0.999))
        rms = np.sqrt(np.mean(x * x))
        X = np.fft.rfft(x * np.hanning(len(x)))
        f = np.fft.rfftfreq(len(x), 1 / sr)
        P = np.abs(X) ** 2
        arms = np.sqrt(np.sum(P * a_weight(np.maximum(f, 1)) ** 2) / np.sum(P)) * rms
        tot = P.sum()
        bands = [P[(f >= lo) & (f < hi)].sum() / tot * 100 for lo, hi in BANDS]
        fr = int(sr * 0.1)
        w = np.sqrt(np.mean(x[:len(x) // fr * fr].reshape(-1, fr) ** 2, axis=1))
        act = w[w > 10 ** (-50 / 20)]
        arms_act = np.sqrt(np.mean(act ** 2)) if len(act) else 0
        print(f"{p[-40:]:40s} {db(peak):6.1f} {clip:5d} {db(rms):6.1f} {db(arms_act):6.1f} {db(arms):6.1f} "
              f"{db(peak) - db(rms):5.1f}  " + ' '.join(f'{b:6.1f}' for b in bands))


if __name__ == '__main__':
    main()
