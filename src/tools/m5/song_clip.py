#!/usr/bin/env python3
"""Listening clip for one song (milestone 5): FF2's SNES original (libgme render of a save
state's .spc, tools/m5/gme_solo.py) and ours (MAME on the real driver, from the song command),
the same stretch of the song, each LEN seconds, level-matched by tools/m5/contact.py.

The SNES stretch is found by matching ours' first 20 s against the SNES render (12-bin chroma
in 100 ms frames, best mean correlation among starts that leave LEN seconds); the printed correlation over the whole stretch says
how closely the two follow each other (notes and harmony, not timbre).

usage: song_clip.py <state.spc> <ours.wav> <ours start s> <label> <out prefix> [len s] [render s]
"""
import json
import os
import subprocess
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import analyze as an  # noqa: E402
import gme_solo  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
HOP = 0.1


def chroma(x, sr):
    h = int(sr * HOP)
    m = len(x) // h
    fr = x[:m * h].reshape(m, h) * np.hanning(h)
    X = np.abs(np.fft.rfft(fr, axis=1)) ** 2
    f = np.fft.rfftfreq(h, 1 / sr)
    ok = (f > 55) & (f < 2000)
    pc = (np.round(12 * np.log2(f[ok] / 440)) % 12).astype(int)
    C = np.zeros((m, 12))
    for i, k in enumerate(np.nonzero(ok)[0]):
        C[:, pc[i]] += X[:, k]
    C = np.sqrt(C)
    return C / (np.linalg.norm(C, axis=1, keepdims=True) + 1e-12)


def main():
    a = sys.argv[1:]
    spc, ours_wav, start, label, pre = a[0], a[1], float(a[2]), a[3], a[4]
    ln = float(a[5]) if len(a) > 5 else 75.0
    rs = float(a[6]) if len(a) > 6 else 220.0
    snes = gme_solo.render(spc, rs)
    y, sr = an.load(ours_wav)
    y = y[int(start * sr):int((start + ln) * sr)]
    Cs, Co = chroma(snes, gme_solo.SR), chroma(y, sr)
    probe = Co[:int(20 / HOP)]
    best = (-1.0, 0)
    for k in range(0, max(1, len(Cs) - int(ln / HOP))):
        c = float(np.mean(np.sum(Cs[k:k + len(probe)] * probe, axis=1)))
        if c > best[0]:
            best = (c, k)
    off = best[1] * HOP
    if off + ln > rs:
        raise SystemExit(f'SNES render too short: match at {off:.1f} s')
    s = snes[int(off * gme_solo.SR):int((off + ln) * gme_solo.SR)]
    n = min(len(Co), len(Cs) - best[1])
    whole = float(np.mean(np.sum(Cs[best[1]:best[1] + n] * Co[:n], axis=1)))
    sw = pre + '_snes.wav'
    ow = pre + '_ours.wav'
    gme_solo.write_wav(sw, s)
    import wave
    with wave.open(ow, 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(sr)
        w.writeframes(np.clip(y * 32767, -32768, 32767).astype('<i2').tobytes())
    pj = pre + '_pairs.json'
    json.dump([dict(label=label, versions=[['FF2 (SNES, libgme)', sw], ['ours (CPS-1, MAME)', ow]])], open(pj, 'w'))
    subprocess.run([sys.executable, '-I', os.path.join(HERE, 'contact.py'), pj, pre], check=True)
    print(f'SNES stretch from render {off:.1f} s (probe chroma {best[0]:.2f}); chroma over {ln:.0f} s {whole:.2f}')
    subprocess.run([sys.executable, '-I', os.path.join(HERE, 'analyze.py'), sw, ow], check=True)


if __name__ == '__main__':
    main()
