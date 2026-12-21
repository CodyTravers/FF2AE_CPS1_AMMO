#!/usr/bin/env python3
"""Sounding pitch of each instrument of FF2's sound driver, from its BRR sample.

For a driver key k the DSP plays the sample at 2^((k - 96) / 12) * ratio times its native
rate (32 kHz), ratio = pitch_scale / 256 * $10B0 / 4096 (VGMTrans's reading of the driver's
pitch table). The sample's own fundamental f0 comes from the autocorrelation of its loop,
so the sounding MIDI note is k + offset with
    offset = 69 - 96 + 12 * log2(f0 * ratio / 440).
One-shot samples (no loop) are reported as unpitched.

usage: pitch.py <aram.bin> [--wav dir]   prints a table and a PITCH dict for arrangements
"""
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import capsnes_seq as cs  # noqa: E402


def f0_of(pcm, loop_start, sr=32000.0):
    x = np.asarray(pcm, float)
    body = x[loop_start:]
    if len(body) < 32:
        return None
    # repeat the loop so the autocorrelation sees whole periods across the seam
    y = np.tile(body, max(2, 4096 // len(body) + 1))
    y = y - y.mean()
    n = len(y)
    r = np.fft.irfft(np.abs(np.fft.rfft(y, 2 * n)) ** 2)[:n]
    r /= r[0] + 1e-9
    lo, hi = int(sr / 2000), min(len(body) + 3, int(sr / 25))
    if hi <= lo + 2:
        return None
    seg = r[lo:hi]
    # first peak within 90% of the best one (avoids octave errors)
    best = seg.max()
    for i in range(1, len(seg) - 1):
        if seg[i] >= 0.9 * best and seg[i] >= seg[i - 1] and seg[i] >= seg[i + 1]:
            p = i + lo
            a, b, c = r[p - 1], r[p], r[p + 1]
            d = 0.5 * (a - c) / (a - 2 * b + c) if (a - 2 * b + c) != 0 else 0
            return sr / (p + d)
    return None


def main():
    a = sys.argv[1:]
    ram = open(a[0], 'rb').read()
    info = cs.locate(ram)
    ins = cs.instruments(ram, info)
    wavdir = a[a.index('--wav') + 1] if '--wav' in a else None
    table = {}
    for k in sorted(ins):
        v = ins[k]
        if k > 40:
            break
        pcm, looped = cs.brr_decode(ram, v['sample'])
        li = (v['loop'] - v['sample']) // 9 * 16
        ratio = v['pitch_scale'] / 256 * 0x10B0 / 4096
        if wavdir:
            import wave
            os.makedirs(wavdir, exist_ok=True)
            with wave.open(os.path.join(wavdir, f'i{k:02d}.wav'), 'wb') as w:
                w.setnchannels(1)
                w.setsampwidth(2)
                w.setframerate(32000)
                w.writeframes(np.clip(np.array(pcm) * 2, -32768, 32767).astype('<i2').tobytes())
        f0 = f0_of(pcm, li) if (looped or v['loop'] != v['sample']) else None
        if f0:
            off = 69 - 96 + 12 * math.log2(f0 * ratio / 440)
            table[k] = round(off, 2)
            print(f'i{k:02d} len {len(pcm):5d} loop {li:5d} f0 {f0:8.2f} Hz ratio {ratio:6.3f} '
                  f'offset {off:+7.2f}')
        else:
            print(f'i{k:02d} len {len(pcm):5d} one-shot (unpitched) ratio {ratio:6.3f}')
    print('PITCH =', {k: round(v) for k, v in table.items()})


if __name__ == '__main__':
    main()
