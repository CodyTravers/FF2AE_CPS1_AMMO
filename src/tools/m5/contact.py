#!/usr/bin/env python3
"""Contact clip for listening comparisons (milestone 5, step 4): pairs of WAVs played in turn
(FF2's SNES sound first, then ours), each pair level-matched (same RMS over its active part,
-20 dBFS, peaks held under -1 dBFS), with a label on screen; written as a 48 kHz WAV and an
mp4 (640x360, 10 fps, the label and the waveform).

Input: a JSON list of {"label": str, "snes": wav, "ours": wav} (optional "gap" seconds), or
{"label": str, "versions": [[tag, wav], ...]} to play several versions in turn (all matched).

usage: contact.py <pairs.json> <out prefix>      writes <prefix>.wav, <prefix>.mp4, <prefix>.srt
"""
import json
import os
import subprocess
import sys
import wave

import numpy as np

SR = 48000
TARGET = -20.0
GAP = 0.35
PAIR_GAP = 0.8


def load(path):
    with wave.open(path) as w:
        sr, ch, n = w.getframerate(), w.getnchannels(), w.getnframes()
        x = np.frombuffer(w.readframes(n), '<i2').astype(np.float32) / 32768
    if ch > 1:
        x = x.reshape(-1, ch).mean(axis=1)
    if sr != SR:
        m = int(len(x) * SR / sr)
        X = np.fft.rfft(x)
        Y = np.zeros(m // 2 + 1, complex)
        k = min(len(X), len(Y))
        Y[:k] = X[:k]
        x = np.fft.irfft(Y, m) * m / len(x)
    return x.astype(np.float32)


def active_rms(x):
    h = int(SR * 0.01)
    n = len(x) // h
    if n == 0:
        return float(np.sqrt(np.mean(x ** 2)) + 1e-9)
    e = np.sqrt(np.mean(x[:n * h].reshape(n, h) ** 2, axis=1))
    act = e[e > e.max() * 0.03]
    return float(np.sqrt(np.mean(act ** 2)) + 1e-9)


def srt_time(t):
    ms = int(round(t * 1000))
    return f'{ms // 3600000:02d}:{ms // 60000 % 60:02d}:{ms // 1000 % 60:02d},{ms % 1000:03d}'


def main():
    pairs = json.load(open(sys.argv[1]))
    pre = sys.argv[2]
    parts, subs, t = [np.zeros(int(0.3 * SR), np.float32)], [], 0.3
    for p in pairs:
        vers = p.get('versions') or [['FF2 (S-DSP model)', p['snes']], ['ours (CPS-1)', p['ours']]]
        xs = [load(w) for _, w in vers]
        gs = [10 ** (TARGET / 20) / active_rms(x) for x in xs]
        g = min(1.0, 10 ** (-1 / 20) / max(max(np.abs(x).max() * gg for x, gg in zip(xs, gs)), 1e-9))
        for tag, x, gg in ((v[0], x, gx * g) for v, x, gx in zip(vers, xs, gs)):
            seg = x * gg
            subs.append((t, t + len(seg) / SR + GAP * 0.8, f"{p['label']}: {tag}"))
            parts += [seg, np.zeros(int(GAP * SR), np.float32)]
            t += len(seg) / SR + GAP
        parts.append(np.zeros(int(p.get('gap', PAIR_GAP) * SR), np.float32))
        t += p.get('gap', PAIR_GAP)
    y = np.concatenate(parts)
    with wave.open(pre + '.wav', 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(np.clip(y * 32767, -32768, 32767).astype('<i2').tobytes())
    subs = [(a0, subs[i + 1][0] if i + 1 < len(subs) else a1, s) for i, (a0, a1, s) in enumerate(subs)]
    with open(pre + '.srt', 'w') as f:
        for i, (a0, a1, s) in enumerate(subs, 1):
            f.write(f'{i}\n{srt_time(a0)} --> {srt_time(a1)}\n{s}\n\n')
    dur = len(y) / SR
    srt = os.path.abspath(pre + '.srt').replace(':', r'\:').replace("'", r"\'")
    flt = (f"[0:a]showwaves=s=640x200:mode=cline:rate=10:colors=0x7fd0ff[w];"
           f"color=c=0x101418:s=640x360:r=10:d={dur:.2f}[bg];[bg][w]overlay=0:150[v0];"
           f"[v0]subtitles='{srt}':force_style='Fontsize=20,Alignment=6,MarginV=24'[v]")
    subprocess.run(['ffmpeg', '-loglevel', 'error', '-y', '-i', pre + '.wav', '-filter_complex', flt,
                    '-map', '[v]', '-map', '0:a', '-c:v', 'libx264', '-preset', 'veryfast', '-crf', '30',
                    '-c:a', 'aac', '-b:a', '128k', '-shortest', pre + '.mp4'], check=True)
    mb = os.path.getsize(pre + '.mp4') / 1e6
    print(f'{len(pairs)} pairs, {dur:.1f} s, {pre}.mp4 {mb:.1f} MB')


if __name__ == '__main__':
    main()
