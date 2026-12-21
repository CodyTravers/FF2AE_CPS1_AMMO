#!/usr/bin/env python3
"""A clip of one attract moment with its picture (milestone 5): FF2 (SNES) first, then our
MAME attract runs (tools/m5/attract_run.sh with VIDEO=1 WAV=1), each segment labeled.

FF2's picture: a Mesen run's per-frame screenshots (<shots>/fNNNNNN.png, Mesen's frame count);
its sound: libgme stereo renders of save-state .spc files (tools/m5/mss_spc.py), each placed at
the frame of its state; an effect the 65816 sends after the state is put in the .spc's port 0
input (<spc>@<command>, as tools/m5/song_spc.py starts a song); a frame ending in '!' silences
the earlier renders from there (an effect restarted on the same voices, with nothing else
sounding). Ours: each run's attract.mp4
picture and attract.wav sound from the MAME frame of a latch command (latch.tsv) minus LEAD
frames. Level: our segments get the gain that brings their A-weighted RMS over the music window
(the song's command, then MUSIC_S seconds) to FF2's over the same window, so the effect keeps
its level against the music on both sides; FF2's stereo is kept (its echo can be out of phase
between left and right), ours is mono on both channels.

usage: moment_clip.py <out.mp4> <shots dir> <ff2 first frame> <ff2 frames> <ff2 cue frame>
         <ff2 music frame> <spc>[@cmd]:<frame>[,...] <cue cmd hex> <music cmd hex>
         <label>:<run dir>[=<earlier run dir>] ...  (=: that earlier run's gain, for a run without
         the music command)
"""
import ctypes
import os
import subprocess
import sys
import tempfile
import wave

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import analyze as an  # noqa: E402
import gme_solo  # noqa: E402

SNES_FPS = 60.0988       # NTSC SNES frame rate
CPS_FPS = 59.637
SR = 48000
MUSIC_S = 2.5
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'


def gme_stereo(spc, seconds):
    g = gme_solo.lib()
    emu = ctypes.c_void_p()
    err = g.gme_open_file(spc.encode(), ctypes.byref(emu), SR)
    if err:
        raise RuntimeError(err.decode())
    try:
        g.gme_ignore_silence(emu, 1)
        g.gme_start_track(emu, 0)
        n = int(seconds * SR)
        out = np.zeros((n, 2), np.float32)
        buf = (ctypes.c_short * (2 * gme_solo.CHUNK))()
        for pos in range(0, n, gme_solo.CHUNK):
            k = min(gme_solo.CHUNK, n - pos)
            g.gme_play(emu, 2 * k, buf)
            out[pos:pos + k] = np.frombuffer(buf, np.int16, 2 * k).astype(np.float32).reshape(k, 2) / 32768
        return out
    finally:
        g.gme_delete(emu)


def with_cmd(spc, cmd, tmp):
    d = bytearray(open(spc, 'rb').read())
    d[0x100 + 0xF4] = cmd
    p = os.path.join(tmp, os.path.basename(spc) + f'.{cmd:02x}.spc')
    open(p, 'wb').write(d)
    return p


def a_rms(x):
    """A-weighted RMS (dB) of a mono signal (analyze.a_weight on the spectrum)."""
    X = np.fft.rfft(x)
    f = np.fft.rfftfreq(len(x), 1 / SR)
    y = np.fft.irfft(X * an.a_weight(np.maximum(f, 1e-3)), len(x))
    return 20 * np.log10(np.sqrt(np.mean(y ** 2)) + 1e-12)


def load_mono(path):
    r = subprocess.run(['ffmpeg', '-v', 'error', '-i', path, '-ac', '1', '-ar', str(SR), '-f', 'f32le', '-'],
                       stdout=subprocess.PIPE, check=True)
    return np.frombuffer(r.stdout, np.float32)


def write_wav(path, st):
    y = np.clip(st * 32767, -32768, 32767).astype('<i2')
    with wave.open(path, 'wb') as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(y.tobytes())


def latch_frame(run, cmd):
    for line in open(os.path.join(run, 'latch.tsv')):
        f, v = line.split()
        if int(v, 16) == cmd:
            return int(f)
    raise SystemExit(f'{run}: command {cmd:02X} not in latch.tsv')


def main():
    a = sys.argv[1:]
    out, shots = a[0], a[1]
    first, nfr, cue, music = (int(x) for x in a[2:6])
    spcs = a[6]
    cue_cmd, music_cmd = int(a[7], 16), int(a[8], 16)
    runs = [x.split(':', 1) for x in a[9:]]
    dur = nfr / SNES_FPS
    lead = (cue - first) / SNES_FPS
    tmp = tempfile.mkdtemp(prefix='moment_clip_')
    # FF2's sound
    ff2 = np.zeros((int(dur * SR), 2), np.float32)
    for item in spcs.split(','):
        src, fr = item.rsplit(':', 1)
        path, cmd = (src.split('@') + [None])[:2]
        if cmd:
            path = with_cmd(path, int(cmd, 16), tmp)
        at = int((int(fr.rstrip('!')) - first) / SNES_FPS * SR)
        if fr.endswith('!'):
            ff2[at:] = 0            # a restart: the voices this render plays cut what sounded before
        y = gme_stereo(path, dur - at / SR)
        ff2[at:at + len(y)] += y
    m0 = int((music - first) / SNES_FPS * SR)
    ref = a_rms(ff2[m0:m0 + int(MUSIC_S * SR)].mean(axis=1))
    segs = [('FF2 (SNES)', None, ff2)]
    gains = {}
    for label, run in runs:    # the runs with the music command first: a '=' run takes one's gain
        if '=' not in run:
            x = load_mono(os.path.join(run, 'attract.wav'))
            t0 = latch_frame(run, cue_cmd) / CPS_FPS - lead
            y = x[int(t0 * SR):int(t0 * SR) + len(ff2)]
            ms = int((latch_frame(run, music_cmd) / CPS_FPS - t0) * SR)
            gains[run] = ref - a_rms(y[ms:ms + int(MUSIC_S * SR)])
    for label, run in runs:
        fixed = None
        if '=' in run:          # <run dir>=<other run dir>: that run's gain (a run without the music command)
            run, other = run.split('=', 1)
            fixed = gains[other]
        x = load_mono(os.path.join(run, 'attract.wav'))
        fc = latch_frame(run, cue_cmd)
        t0 = fc / CPS_FPS - lead
        y = x[int(t0 * SR):int(t0 * SR) + len(ff2)]
        if fixed is not None:
            gain = fixed
            print(f'{label}: cue frame {fc}, gain {gain:+.1f} dB (given)')
        else:
            fm = latch_frame(run, music_cmd)
            ms = int((fm / CPS_FPS - t0) * SR)
            gain = ref - a_rms(y[ms:ms + int(MUSIC_S * SR)])
            print(f'{label}: cue frame {fc}, music frame {fm} ({fm - fc} frames later; FF2 {music - cue}), gain {gain:+.1f} dB')
        y = y * 10 ** (gain / 20)
        segs.append((label, (os.path.join(run, 'attract.mp4'), t0), np.stack([y, y], axis=1)))
    pk = max(float(np.abs(s[2]).max()) for s in segs)
    norm = 0.89 / pk                # the loudest peak at -1 dBFS, the same scale for every segment
    parts = []
    for k, (label, vid, snd) in enumerate(segs):
        wv = os.path.join(tmp, f's{k}.wav')
        write_wav(wv, snd * norm)
        txt = label.replace(':', '\\:')
        draw = (f"drawtext=fontfile={FONT}:text='{txt}':x=16:y=16:fontsize=34:fontcolor=white:"
                f"box=1:boxcolor=black@0.6:boxborderw=8")
        mp = os.path.join(tmp, f's{k}.mp4')
        if vid is None:
            vin = ['-framerate', f'{SNES_FPS:.4f}', '-start_number', str(first), '-i', os.path.join(shots, 'f%06d.png')]
        else:
            vin = ['-ss', f'{vid[1]:.4f}', '-i', vid[0]]
        subprocess.run(['ffmpeg', '-v', 'error', '-y'] + vin + ['-i', wv, '-map', '0:v', '-map', '1:a', '-t', f'{dur:.4f}',
                        '-vf', f'scale=896:672:flags=neighbor,setsar=1,fps=60,{draw}', '-c:v', 'libx264', '-pix_fmt', 'yuv420p',
                        '-crf', '20', '-c:a', 'aac', '-b:a', '192k', '-ar', str(SR), mp], check=True)
        parts.append(mp)
    lst = os.path.join(tmp, 'list.txt')
    open(lst, 'w').write(''.join(f"file '{p}'\n" for p in parts))
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'concat', '-safe', '0', '-i', lst, '-c', 'copy', out], check=True)
    print(f'{out}: {len(segs)} segments of {dur:.2f} s, FF2 music window A-RMS {ref:.1f} dB, scale {20 * np.log10(norm):+.1f} dB')


if __name__ == '__main__':
    main()
