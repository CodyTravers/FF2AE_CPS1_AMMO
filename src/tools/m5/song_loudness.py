#!/usr/bin/env python3
"""Song-to-song loudness (milestone 5): FF2's songs (libgme, each from its start:
tools/m5/song_spc.py) against ours (the driver model, tools/m5/drvmodel.py + ymrender, from an
all-songs build's songs.json), A-weighted RMS over one loop from the loop point (looping songs)
or the whole song (one-shots). Prints both and the master level change (dB) that gives ours
FF2's song-to-song differences, anchored to the anchor song (stage 1, block 1: change 0).

Ours is on the CPS-1 board's mix (tools/m5/board_gain.py); --mame: MAME's mix.

usage: song_loudness.py <songs.json> <kit dir> <work dir> [anchor block] [blocks...] [--mame]
"""
import json
import os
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
P = os.path.join(HERE, '..', '..')
YMRENDER = os.path.join(P, 'out', 'm5', 'bin', 'ymrender')


def a_rms(x, sr):
    """A-weighted RMS in dBFS (as tools/m5/analyze.py)."""
    rms = np.sqrt(np.mean(x * x))
    X = np.fft.rfft(x * np.hanning(len(x)))
    f = np.fft.rfftfreq(len(x), 1 / sr)
    Pw = np.abs(X) ** 2
    return an.db(np.sqrt(np.sum(Pw * an.a_weight(np.maximum(f, 1)) ** 2) / np.sum(Pw)) * rms)


def span(n):
    song = json.load(open(os.path.join(P, 'out', 'm5', 'romsongs', f's{n:02d}.json')))
    loop_t, end_t = ar.song_span(song)
    if loop_t is None:
        return 0.0, sl.tick_s(song, end_t)
    off = sl.tick_s(song, loop_t)
    return off, sl.tick_s(song, end_t) - off


def main():
    a = sys.argv[1:]
    on_board = '--mame' not in a
    a = [x for x in a if x != '--mame']
    songs = json.load(open(a[0]))
    kit, work = a[1], a[2]
    anchor = int(a[3]) if len(a) > 3 else 1
    blocks = [int(x) for x in a[4:]] or list(range(len(songs)))
    if anchor not in blocks:
        blocks = [anchor] + blocks
    os.makedirs(work, exist_ok=True)
    oki = os.path.join(work, 'oki.bin')
    with open(oki, 'wb') as f:
        for n in ('rcm_18.11c', 'rcm_19.12c'):
            f.write(open(os.path.join(kit, n), 'rb').read())
    base = os.path.join(P, 'out', 'm5', 'gsolo', 's6_seg34.spc')
    res = {}
    for n in blocks:
        off, secs = span(n)
        spc = os.path.join(work, f'start_s{n:02d}.spc')
        subprocess.run([sys.executable, '-I', os.path.join(HERE, 'song_spc.py'), base, str(n), spc],
                       check=True, stdout=subprocess.DEVNULL)
        x = gme_solo.render(spc, off + secs)[int(off * gme_solo.SR):]
        sj = os.path.join(work, 'song.json')
        json.dump(songs[n], open(sj, 'w'))
        ch = songs[n]['chans']
        y, sr = bg.model_render(sj, oki, range(len(ch)), lambda i: ch[i][0] == 2, off + secs, work, 'm', on_board)
        y = y[int(off * sr):]
        res[n] = (a_rms(x, gme_solo.SR), a_rms(y, sr), off, secs)
    s0, o0 = res[anchor][0], res[anchor][1]
    print(f'{"block":>5} {"from s":>7} {"secs":>6} {"FF2 dBA":>8} {"ours dBA":>9} {"FF2 rel":>8} {"ours rel":>9} {"master":>7}')
    for n in blocks:
        s, o, off, secs = res[n]
        print(f'{n:5d} {off:7.2f} {secs:6.1f} {s:8.1f} {o:9.1f} {s - s0:8.1f} {o - o0:9.1f} {(s - s0) - (o - o0):7.1f}')


if __name__ == '__main__':
    main()
