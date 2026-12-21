#!/usr/bin/env python3
"""Renders an .spc on libgme (the system library, through ctypes) with only some S-DSP voices
sounding: gme_mute_voices with the other voices' bits set. Unlike tools/m5/spc_isolate.py the
song data and the sample directory are untouched, so every voice plays exactly as on the
SNES; the muted voices are only left out of the mix (echo included: a voice's echo input is
muted with it).

FF2's driver puts sequence voice v on DSP voice 7 - v (stage 1 state: sequence voice 1, the
lead, on DSP voice 6 with sample $13; sequence voice 4, the bass, on DSP voice 3 with $1C).

usage: gme_solo.py <in.spc> <out.wav> <seconds> [dsp voice,...]   (no voices = all)
       writes a 32 kHz mono WAV ((L + R) / 2); the render length is bounded by <seconds>
"""
import ctypes
import sys
import wave

import numpy as np

SR = 32000
CHUNK = 8192


def lib():
    g = ctypes.CDLL('libgme.so.0')
    g.gme_open_file.argtypes = [ctypes.c_char_p, ctypes.POINTER(ctypes.c_void_p), ctypes.c_int]
    g.gme_open_file.restype = ctypes.c_char_p
    g.gme_start_track.argtypes = [ctypes.c_void_p, ctypes.c_int]
    g.gme_start_track.restype = ctypes.c_char_p
    g.gme_play.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.POINTER(ctypes.c_short)]
    g.gme_play.restype = ctypes.c_char_p
    g.gme_mute_voices.argtypes = [ctypes.c_void_p, ctypes.c_int]
    g.gme_ignore_silence.argtypes = [ctypes.c_void_p, ctypes.c_int]
    g.gme_voice_count.argtypes = [ctypes.c_void_p]
    g.gme_delete.argtypes = [ctypes.c_void_p]
    return g


def render(spc, seconds, voices=None):
    """Float mono array at 32 kHz, full scale 1.0; voices = DSP voice numbers kept (None = all)."""
    g = lib()
    emu = ctypes.c_void_p()
    err = g.gme_open_file(spc.encode(), ctypes.byref(emu), SR)
    if err:
        raise RuntimeError(err.decode())
    try:
        g.gme_ignore_silence(emu, 1)
        err = g.gme_start_track(emu, 0)
        if err:
            raise RuntimeError(err.decode())
        nv = g.gme_voice_count(emu)
        if voices is not None:
            g.gme_mute_voices(emu, ((1 << nv) - 1) & ~sum(1 << v for v in voices))
        total = int(seconds * SR)
        out = np.zeros(total, np.float32)
        buf = (ctypes.c_short * (2 * CHUNK))()
        pos = 0
        while pos < total:
            n = min(CHUNK, total - pos)
            err = g.gme_play(emu, 2 * n, buf)
            if err:
                raise RuntimeError(err.decode())
            s = np.frombuffer(buf, np.int16, 2 * n).astype(np.float32).reshape(n, 2)
            out[pos:pos + n] = s.mean(axis=1) / 32768
            pos += n
        return out
    finally:
        g.gme_delete(emu)


def write_wav(path, x, rate=SR):
    y = np.clip(np.asarray(x) * 32767, -32768, 32767).astype('<i2')
    with wave.open(path, 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(y.tobytes())


def main():
    a = sys.argv[1:]
    voices = [int(v) for v in a[3].split(',')] if len(a) > 3 else None
    x = render(a[0], float(a[2]), voices)
    write_wav(a[1], x)
    pk = float(np.abs(x).max())
    print(f'{len(x) / SR:.1f} s, voices {voices or "all"}, peak {20 * np.log10(pk + 1e-12):.1f} dBFS')


if __name__ == '__main__':
    main()
