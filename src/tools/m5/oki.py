#!/usr/bin/env python3
"""OKI MSM6295 tools for milestone 5: an ADPCM encoder and decoder, a phrase-ROM builder,
and a synthesized drum kit (no sampled source material).

CPS-1: the OKI runs at 1 MHz with pin 7 high, so samples play at 1e6 / 132 = 7575.76 Hz.
ROM: 256 KB; entries 1-127 of the phrase table at 8 * n hold the start and end address
(3 bytes each, big-endian); the data of each phrase is 4-bit ADPCM, high nibble first.

usage: oki.py kit <out dir>
       builds the synthesized kit: rcm_18.11c, rcm_19.12c, kit.json, WAVs (the crash is
       round 2's noise crash).
"""
import json
import math
import os
import struct
import sys
import wave

import numpy as np

RATE = 1e6 / 132
STEPS = [int(16.0 * 1.1 ** n) for n in range(49)]
ADJ = [-1, -1, -1, -1, 2, 4, 6, 8]


def encode(x, beam=0):
    """x: float array in -1..1 -> bytes of 4-bit ADPCM (12-bit decoder range). beam > 0: the
    nibbles that minimize the squared error over the whole phrase among `beam` kept paths
    (encode_beam); 0: the nibble nearest each sample in turn."""
    if beam:
        return encode_beam(x, beam)
    target = np.clip(np.round(np.asarray(x) * 2047), -2048, 2047).astype(int)
    sig, si = 0, 0
    nibs = []
    for t in target:
        step = STEPS[si]
        best, bv, bs = None, None, None
        for n in range(16):
            d = ((2 * (n & 7) + 1) * step) // 8
            v = sig - d if n & 8 else sig + d
            v = max(-2048, min(2047, v))
            e = abs(v - t)
            if best is None or e < best:
                best, bv, bn = e, v, n
        sig = bv
        si = max(0, min(48, si + ADJ[bn & 7]))
        nibs.append(bn)
    if len(nibs) % 2:
        nibs.append(0)
    return bytes((nibs[i] << 4) | nibs[i + 1] for i in range(0, len(nibs), 2))


def encode_beam(x, beam):
    """Beam search over the decoder's states: at each sample every kept path is extended by
    the 16 nibbles, paths that reach the same (signal, step index) keep only the cheapest,
    and the `beam` cheapest by squared error so far go on; the cheapest at the end is
    traced back. The decoder is the same as decode()'s, so the result plays on any MSM6295.
    Against the nearest-nibble encoder: +1.5 to +3 dB signal to error on FF2's voice effects
    (49 20.9 -> 23.8 dB, 72 27.0 -> 28.8 dB at beam 64)."""
    target = np.clip(np.round(np.asarray(x) * 2047), -2048, 2047).astype(np.int64)
    steps = np.array(STEPS, np.int64)
    nib = np.arange(16)
    mag = 2 * (nib & 7) + 1
    sgn = np.where(nib & 8, -1, 1)
    adj = np.array(ADJ, np.int64)[nib & 7]
    sig = np.zeros(1, np.int64)
    si = np.zeros(1, np.int64)
    cost = np.zeros(1)
    hist = []
    for t in target:
        d = (mag[None, :] * steps[si][:, None]) // 8
        v = np.clip(sig[:, None] + sgn[None, :] * d, -2048, 2047).ravel()
        c = (cost[:, None] + (np.clip(sig[:, None] + sgn[None, :] * d, -2048, 2047) - t) ** 2).ravel()
        nsi = np.clip(si[:, None] + adj[None, :], 0, 48).ravel()
        key = v * 64 + nsi
        order = np.lexsort((c, key))
        ks = key[order]
        first = np.ones(len(order), bool)
        first[1:] = ks[1:] != ks[:-1]
        cand = order[first]
        if len(cand) > beam:
            cand = cand[np.argpartition(c[cand], beam)[:beam]]
        hist.append(cand)
        sig, si, cost = v[cand], nsi[cand], c[cand]
    b = int(np.argmin(cost))
    nibs = []
    for cand in reversed(hist):
        idx = int(cand[b])
        nibs.append(idx % 16)
        b = idx // 16
    nibs.reverse()
    if len(nibs) % 2:
        nibs.append(0)
    return bytes((nibs[i] << 4) | nibs[i + 1] for i in range(0, len(nibs), 2))


def decode(data):
    sig, si = 0, 0
    out = []
    for b in data:
        for n in (b >> 4, b & 15):
            step = STEPS[si]
            d = ((2 * (n & 7) + 1) * step) // 8
            sig = sig - d if n & 8 else sig + d
            sig = max(-2048, min(2047, sig))
            si = max(0, min(48, si + ADJ[n & 7]))
            out.append(sig / 2048.0)
    return np.array(out)


def build_rom(phrases):
    """phrases: list of ADPCM byte strings (phrase 1 first). Returns the 256 KB image."""
    rom = bytearray(b'\x00' * 0x40000)
    pos = 0x400
    for i, d in enumerate(phrases, start=1):
        end = pos + len(d) - 1
        if end >= len(rom):
            raise SystemExit('OKI ROM full')
        rom[8 * i:8 * i + 6] = bytes([pos >> 16, (pos >> 8) & 255, pos & 255,
                                      end >> 16, (end >> 8) & 255, end & 255])
        rom[pos:end + 1] = d
        pos = end + 1
    return rom, pos


def write_wav(path, x, rate=RATE):
    y = np.clip(np.asarray(x) * 32767, -32768, 32767).astype('<i2')
    with wave.open(path, 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(int(round(rate)))
        w.writeframes(y.tobytes())


# ---- synthesized kit (rendered at 4x and decimated, so the 7.6 kHz version has no alias) ----
OS = 4
SR = RATE * OS
rng = np.random.default_rng(1993)


def t_axis(sec):
    return np.arange(int(sec * SR)) / SR


def decimate(x):
    k = np.hanning(4 * OS + 1)
    k /= k.sum()
    y = np.convolve(x, k, mode='same')
    return y[::OS]


def sat(x, drive):
    return np.tanh(x * drive) / np.tanh(drive)


def onepole_hp(x, fc):
    a = math.exp(-2 * math.pi * fc / SR)
    y = np.zeros_like(x)
    prev_x = prev_y = 0.0
    for i, v in enumerate(x):
        prev_y = a * (prev_y + v - prev_x)
        prev_x = v
        y[i] = prev_y
    return y


def onepole_lp(x, fc):
    a = math.exp(-2 * math.pi * fc / SR)
    y = np.zeros_like(x)
    s = 0.0
    for i, v in enumerate(x):
        s = (1 - a) * v + a * s
        y[i] = s
    return y


def norm(x, peak=0.97):
    return x / np.max(np.abs(x)) * peak


def kick(f0=170.0, f1=48.0, sweep=0.045, dec=0.32, drive=2.2, click=0.35):
    t = t_axis(dec * 1.6)
    f = f1 + (f0 - f1) * np.exp(-t / sweep)
    ph = 2 * np.pi * np.cumsum(f) / SR
    body = np.sin(ph) * np.exp(-t / dec)
    cl = onepole_hp(rng.standard_normal(len(t)), 900) * np.exp(-t / 0.004) * click
    return norm(sat(body + cl, drive))


def snare(tone=(190.0, 340.0), tdec=0.07, ndec=0.16, nmix=0.85, drive=1.8, bright=1400.0):
    t = t_axis(ndec * 3.0)
    f = tone[0] * (1 + 0.25 * np.exp(-t / 0.01))
    body = (np.sin(2 * np.pi * np.cumsum(f) / SR) +
            0.5 * np.sin(2 * np.pi * tone[1] * t)) * np.exp(-t / tdec)
    n = onepole_hp(rng.standard_normal(len(t)), bright)
    n = onepole_lp(n, 7000) * np.exp(-t / ndec)
    return norm(sat(0.8 * body + nmix * n * 1.6, drive))


def cymbal_noise(length, hp, tilt=3000.0):
    """Unpitched cymbal source: white noise, high-passed twice at hp, with a gentle rise toward
    tilt (a one-pole low-pass subtracted at a third of its level), so no partial stands out."""
    n = rng.standard_normal(int(length * SR))
    n = onepole_hp(onepole_hp(n, hp), hp)
    return n - 0.33 * onepole_lp(n, tilt)


def hat(dec=0.035, fc=3000.0, length=None):
    t = t_axis(length or dec * 5)
    n = cymbal_noise(len(t) / SR, fc)
    env = np.exp(-t / dec) * (1 - np.exp(-t / 0.0005))
    return norm(n * env)


def crash(dec=0.9, length=2.6):
    """Noise crash: 1 ms attack, a fast 60 ms wash over a long exponential tail."""
    t = t_axis(length)
    n = cymbal_noise(length, 1100, 2600)
    env = (0.45 * np.exp(-t / 0.06) + 0.55 * np.exp(-t / dec)) * (1 - np.exp(-t / 0.001))
    return norm(n * env)


def tom(f0=150.0, dec=0.25):
    t = t_axis(dec * 2.2)
    f = f0 * (1 + 0.6 * np.exp(-t / 0.03))
    b = np.sin(2 * np.pi * np.cumsum(f) / SR) * np.exp(-t / dec)
    n = onepole_hp(rng.standard_normal(len(t)), 1500) * np.exp(-t / 0.02) * 0.3
    return norm(sat(b + n, 1.6))


def clap():
    t = t_axis(0.35)
    n = onepole_lp(onepole_hp(rng.standard_normal(len(t)), 900), 3800)
    env = np.zeros_like(t)
    for d in (0.0, 0.011, 0.022):
        env += np.where(t >= d, np.exp(-(t - d) / 0.006), 0)
    env += np.where(t >= 0.03, np.exp(-(t - 0.03) / 0.09), 0)
    return norm(n * env)


KIT = {
    'kick': lambda: kick(dec=0.2, sweep=0.04),
    'kick_soft': lambda: kick(f0=130, f1=45, sweep=0.05, dec=0.38, drive=1.3, click=0.12),
    'snare': lambda: snare(),
    'snare_soft': lambda: snare(tone=(175.0, 300.0), ndec=0.13, nmix=0.6, drive=1.2, bright=900),
    'hat_c': lambda: hat(0.03),
    'hat_o': lambda: hat(0.2, 2400, 0.7),
    'crash': lambda: crash(),
    'tom_hi': lambda: tom(190),
    'tom_mid': lambda: tom(140),
    'tom_lo': lambda: tom(100, 0.3),
    'clap': lambda: clap(),
}


def load_wav(path):
    with wave.open(path) as w:
        sr, ch = w.getframerate(), w.getnchannels()
        x = np.frombuffer(w.readframes(w.getnframes()), '<i2').astype(float) / 32768
    if ch > 1:
        x = x.reshape(-1, ch).mean(axis=1)
    return x, sr


def to_oki_rate(x, sr):
    """Band-limits to the OKI's Nyquist (FFT brick wall at 3.7 kHz) and resamples to RATE."""
    X = np.fft.rfft(x)
    f = np.fft.rfftfreq(len(x), 1 / sr)
    X[f > 3700] = 0
    y = np.fft.irfft(X, len(x))
    t = np.arange(int(len(x) * RATE / sr)) * sr / RATE
    return np.interp(t, np.arange(len(y)), y)


def trim_tail(y, floor_db=-48.0, fade=0.05):
    """Ends the phrase where its 10 ms RMS first falls below floor_db of the peak (after the
    peak), with a short fade."""
    h = int(RATE * 0.01)
    n = len(y) // h
    e = np.sqrt(np.mean(y[:n * h].reshape(n, h) ** 2, axis=1))
    thr = e.max() * 10 ** (floor_db / 20)
    pk = int(np.argmax(e))
    last = next((i for i in range(pk, n) if e[i] < thr), n)
    y = y[:last * h].copy()
    k = min(len(y), int(fade * RATE))
    y[-k:] *= np.linspace(1, 0, k)
    return y


def crash_shaped(path, seed=2):
    """White noise given a reference WAV's spectrum (below the OKI's Nyquist, smoothed over 1/6
    octave, so no partial is copied) and its amplitude envelope (10 ms RMS, smoothed over 30 ms).
    tools/m5/oki_conv.py's shaped() passes its own S-DSP render of the sound."""
    x, sr = load_wav(path)
    ref = to_oki_rate(x, sr)
    n = len(ref)
    R = np.abs(np.fft.rfft(ref * np.hanning(n)))
    f = np.fft.rfftfreq(n, 1 / RATE)
    sm = np.zeros_like(R)
    for i, fc in enumerate(f):
        lo, hi = fc * 2 ** (-1 / 12), fc * 2 ** (1 / 12)
        m = (f >= lo) & (f <= max(hi, lo + 2 * RATE / n))
        sm[i] = np.sqrt(np.mean(R[m] ** 2)) if m.any() else 0
    g = np.random.default_rng(seed)
    N = g.standard_normal(n)
    y = np.fft.irfft(np.fft.rfft(N) * sm / (sm.max() + 1e-12), n)
    h = int(RATE * 0.01)
    k = n // h
    e = np.sqrt(np.mean(ref[:k * h].reshape(k, h) ** 2, axis=1))
    e = np.convolve(e, np.ones(3) / 3, 'same')
    env = np.interp(np.arange(n), np.arange(k) * h + h / 2, e)
    w = np.sqrt(np.mean(y[:k * h].reshape(k, h) ** 2, axis=1))
    wenv = np.interp(np.arange(n), np.arange(k) * h + h / 2, np.convolve(w, np.ones(9) / 9, 'same'))
    return norm(trim_tail(y / (wenv + 1e-9) * env), 0.95)


def build_kit(out):
    """The synthesized kit (every KIT sound) as OKI ROMs, kit.json and WAVs in out."""
    os.makedirs(out, exist_ok=True)
    names = list(KIT)
    datas = []
    for n in names:
        x = norm(decimate(KIT[n]()), 0.95)
        d = encode(x)
        datas.append(d)
        write_wav(os.path.join(out, n + '.wav'), decode(d))
    rom, used = build_rom(datas)
    open(os.path.join(out, 'rcm_18.11c'), 'wb').write(rom[:0x20000])
    open(os.path.join(out, 'rcm_19.12c'), 'wb').write(rom[0x20000:])
    json.dump({n: i + 1 for i, n in enumerate(names)}, open(os.path.join(out, 'kit.json'), 'w'))
    print(f'{len(names)} phrases, {used} of {len(rom)} bytes')


if __name__ == '__main__':
    if sys.argv[1] == 'kit':
        build_kit(sys.argv[2])
