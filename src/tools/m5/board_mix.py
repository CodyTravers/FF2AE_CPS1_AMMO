#!/usr/bin/env python3
"""The CPS-1 board's mix (milestone 5): the OKI's level against the YM2151 on a board, taken
from jtcps1 (the MiSTer core; its FM / PCM balance was fitted to PCB recordings: jtcores issues
#151 and #556), against MAME's (cps1.cpp's routes, no board measurement), and the songs' drum
balance against FF2 on that mix.

gain: the same build's attract recorded in MAME (tools/m5/attract_run.sh WAV=1) and on the
MiSTer (an HDMI capture card's audio from the core's load), aligned on the CAPCOM logo's music and
refined by envelope correlation. Per third-octave band, the MiSTer / MAME power ratio over the
FM-only stretches (the logo's song 0, effect 12, song 9: no OKI channel plays) and over the
OKI-only stretches (the story's laugh and thunders, the demo play's effects: no music), in MAME
frames from latch.tsv. The OKI's gain against the FM on the board relative to MAME's mix is
their difference; bands where the OKI stretches hold under -45 dB of their strongest band take
the nearest measured band's value (marked). Writes <out.json>.

songs: per song block (each from its start, one loop from the loop point or the whole song,
at most MAX_S seconds as song_loudness.py), FF2's DSP voices solo (libgme, tools/m5/gme_solo.py)
and ours by SNES voice and channel type (the driver model, tools/m5/drvmodel.py M5_SOLO, and
ymrender in MAME's mix), the OKI parts passed through the board gain. Drum voices are the SNES
voices ours plays on OKI channels only, the others on FM only; a voice on both is left out of
the balance (listed). Prints, A-weighted, the drum voices against the others: FF2, ours in
MAME's mix, ours on the board's, and the difference to FF2 (positive: our drums hot), and each
drum voice's share against FF2's as tools/m5/song_levels.py does.

usage: board_mix.py gain <mame attract dir> <mister wav> <out.json>
       board_mix.py songs <game sound dir> <board.json> <work dir> [blocks...]
       (game sound dir: tools/m5/build_game_sound.sh's output: romsongs/, kit/)
"""
import importlib.util
import json
import os
import subprocess
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import analyze as an  # noqa: E402
import board_gain as bg  # noqa: E402
import arrange as ar  # noqa: E402
import gme_solo  # noqa: E402
import song_levels as sl  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
P = os.path.join(HERE, '..', '..')
YMRENDER = os.path.join(P, 'out', 'm5', 'bin', 'ymrender')
BASE = os.path.join(P, 'out', 'm5', 'gsolo', 's6_seg34.spc')   # song_loudness.py's base state
CPS_FPS = 59.637
SR = 48000
MAX_S = 45.0
FLOOR_DB = -45.0
# third-octave centres 50 Hz - 12.5 kHz
CENTRES = [50 * 2 ** (k / 3) for k in range(0, 25)]


def load_mono(path):
    r = subprocess.run(['ffmpeg', '-v', 'error', '-i', path, '-ac', '1', '-ar', str(SR), '-f', 'f32le', '-'],
                       stdout=subprocess.PIPE, check=True)
    return np.frombuffer(r.stdout, np.float32).astype(float)


def band_power(x):
    X = np.abs(np.fft.rfft(x * np.hanning(len(x)))) ** 2
    f = np.fft.rfftfreq(len(x), 1 / SR)
    return np.array([X[(f >= c / 2 ** (1 / 6)) & (f < c * 2 ** (1 / 6))].sum() for c in CENTRES])


def onset(x, th_db=-45.0):
    n = int(0.01 * SR)
    th = 10 ** (th_db / 20)
    for i in range(0, len(x) - n, n):
        if np.sqrt(np.mean(x[i:i + n] ** 2)) > th:
            return i / SR
    raise SystemExit('no sound')


def envelope(x, t0, t1, h=480):
    s = x[int(t0 * SR):int(t1 * SR)]
    n = len(s) // h
    return np.log(np.sqrt(np.mean(s[:n * h].reshape(n, h) ** 2, axis=1)) + 1e-5)


def gain(a):
    run, mister, out = a
    y = load_mono(os.path.join(run, 'attract.wav'))
    x = load_mono(mister)
    lat = [(int(f), v) for f, v in (ln.split() for ln in open(os.path.join(run, 'latch.tsv')))]
    first = {}
    for f, v in lat:
        first.setdefault(v, f)
    f_logo = first['01']
    oy, ox = onset(y), onset(x)
    ey = envelope(y, oy + 20, oy + 60)
    def corr(d):
        ex = envelope(x, ox + d + 20, ox + d + 60)
        k = min(len(ex), len(ey))
        return np.corrcoef(ey[:k], ex[:k])[0, 1]
    best = max((corr(d), d) for d in np.arange(-1.5, 1.5, 0.01))
    ox += best[1]
    span = (len(x) / SR - ox) + f_logo / CPS_FPS      # MAME seconds the MiSTer capture covers

    def t(fr):
        return (fr - f_logo) / CPS_FPS

    fm = [(f_logo, first['8C'] - 10), (first['8C'], first['8C'] + 60), (first['0A'], first['B1'] - 30)]
    oki = [(first['B1'], first['13'] - 5)]
    f2 = [f for f, v in lat if v == 'F2']
    if len(f2) >= 2:                                  # the demo: its area load's $F2, then effects only
        oki.append((f2[1] + 60, int(span * CPS_FPS) - 60))
    res = {}
    for name, segs in (('fm', fm), ('oki', oki)):
        py, px = np.zeros(len(CENTRES)), np.zeros(len(CENTRES))
        for a0, a1 in segs:
            if a1 <= a0:
                continue
            py += band_power(y[int((oy + t(a0)) * SR):int((oy + t(a1)) * SR)])
            px += band_power(x[int((ox + t(a0)) * SR):int((ox + t(a1)) * SR)])
        res[name] = (py, px)
    r_fm = 10 * np.log10(res['fm'][1] / res['fm'][0])
    r_oki = 10 * np.log10(res['oki'][1] / res['oki'][0])
    lvl = 10 * np.log10(res['oki'][0] / res['oki'][0].max())
    ok = lvl > FLOOR_DB
    g = r_oki - r_fm
    idx = np.nonzero(ok)[0]
    held = []
    for i in range(len(g)):
        if not ok[i]:
            g[i] = g[idx[np.argmin(np.abs(idx - i))]]
            held.append(i)
    rows = [dict(hz=round(c, 1), fm_db=round(float(r_fm[i]), 2), oki_db=round(float(r_oki[i]), 2),
                 oki_level_db=round(float(lvl[i]), 1), gain_db=round(float(g[i]), 2), held=i in held)
            for i, c in enumerate(CENTRES)]
    json.dump(dict(align_corr=round(float(best[0]), 3), fm_segments=fm, oki_segments=oki, bands=rows),
              open(out, 'w'), indent=1)
    print(f'aligned: envelope correlation {best[0]:.3f}')
    print(f'{"Hz":>8} {"FM dB":>7} {"OKI dB":>7} {"OKI lvl":>8} {"gain":>6}')
    for r in rows:
        print(f'{r["hz"]:8.0f} {r["fm_db"]:7.1f} {r["oki_db"]:7.1f} {r["oki_level_db"]:8.1f} {r["gain_db"]:6.1f}'
              + (' (held)' if r['held'] else ''))


def arr_path(n):
    if n == 1:
        return os.path.join(HERE, 'arr_stage1_a4.py')
    p = os.path.join(HERE, f'arr_s{n:02d}.py')
    return p if os.path.exists(p) else os.path.join(HERE, 'arr_auto.py')


def render(sj, oki, chans, secs, work, tag, env_extra=None):
    log, wav = os.path.join(work, f'{tag}.log'), os.path.join(work, f'{tag}.wav')
    env = dict(os.environ, M5_SOLO=','.join(str(i) for i in chans), **(env_extra or {}))
    subprocess.run([sys.executable, '-I', os.path.join(HERE, 'drvmodel.py'), sj, log, str(secs)],
                   env=env, check=True)
    subprocess.run([YMRENDER, log, oki, wav, str(secs)], check=True, stdout=subprocess.DEVNULL)
    return an.load(wav)


def song_parts(game, n, work):
    """(song, arr, record path, oki path, from s, seconds) of block n."""
    song = json.load(open(os.path.join(game, 'romsongs', f's{n:02d}.json')))
    kit = os.path.join(game, 'kit')
    sp = importlib.util.spec_from_file_location(f'arr{n}', arr_path(n))
    arr = importlib.util.module_from_spec(sp)
    sp.loader.exec_module(arr)
    if hasattr(arr, 'make'):
        arr = arr.make(song)
    res = ar.build(song, arr, json.load(open(os.path.join(kit, 'kit.json'))),
                   json.load(open(os.path.join(kit, 'kit_meta.json'))))
    sj = os.path.join(work, f's{n:02d}_song.json')
    json.dump(ar.song_record(res), open(sj, 'w'))
    oki = os.path.join(work, 'oki.bin')
    if not os.path.exists(oki):
        with open(oki, 'wb') as f:
            for k in ('rcm_18.11c', 'rcm_19.12c'):
                f.write(open(os.path.join(kit, k), 'rb').read())
    loop_t, end_t = ar.song_span(song)
    off = sl.tick_s(song, loop_t) if loop_t is not None else 0.0
    secs = min(MAX_S, sl.tick_s(song, end_t) - off)
    return song, arr, sj, oki, off, secs


def songs(a):
    game, board_p, work = a[:3]
    board = json.load(open(board_p))
    blocks = [int(x) for x in a[3:]] or list(range(19))
    os.makedirs(work, exist_ok=True)
    out = {}
    for n in blocks:
        song, arr, sj, oki, off, secs = song_parts(game, n, work)
        spc = os.path.join(work, f'start_s{n:02d}.spc')
        subprocess.run([sys.executable, '-I', os.path.join(HERE, 'song_spc.py'), BASE, str(n), spc],
                       check=True, stdout=subprocess.DEVNULL)
        srcs = [c['src'] if isinstance(c['src'], list) else [c['src']] for c in arr.CHANNELS]
        voices = sorted({v for s in srcs for v in s})
        kind = {}
        for v in voices:
            ks = {arr.CHANNELS[i]['type'] for i, s in enumerate(srcs) if v in s}
            kind[v] = 'drum' if ks == {'oki'} else 'pitched' if ks == {'fm'} else 'both'
        ff2, mame, brd = {}, {}, {}
        for v in voices:
            x = gme_solo.render(spc, off + secs, [7 - v])[int(off * gme_solo.SR):]
            ff2[v] = sl.a_energy(x, gme_solo.SR)
            mame[v] = brd[v] = 0.0
            for typ in ('fm', 'oki'):
                ch = [i for i, s in enumerate(srcs) if v in s and arr.CHANNELS[i]['type'] == typ]
                if not ch:
                    continue
                y, sr = render(sj, oki, ch, off + secs, work, f's{n:02d}_v{v}_{typ}')
                y = y[int(off * sr):]
                e = sl.a_energy(y, sr)
                mame[v] += e
                brd[v] += sl.a_energy(bg.board_filter(y, sr, board), sr) if typ == 'oki' else e

        def bal(d):
            dr = sum(d[v] for v in voices if kind[v] == 'drum')
            pt = sum(d[v] for v in voices if kind[v] == 'pitched')
            return 10 * np.log10(dr / pt) if dr > 0 and pt > 0 else float('nan')
        b_ff2, b_mame, b_brd = bal(ff2), bal(mame), bal(brd)
        tf, tm, tb = sum(ff2.values()), sum(mame.values()), sum(brd.values())
        per = {v: dict(kind=kind[v], ff2=10 * np.log10(ff2[v] / tf + 1e-12),
                       mame=10 * np.log10(mame[v] / tm + 1e-12), board=10 * np.log10(brd[v] / tb + 1e-12))
               for v in voices}
        out[n] = dict(seconds=round(secs, 1), from_s=round(off, 2), ff2=b_ff2, mame=b_mame, board=b_brd,
                      hot_mame=b_mame - b_ff2, hot_board=b_brd - b_ff2,
                      both=[v for v in voices if kind[v] == 'both'], voices=per)
        print(f'block {n:2d}: drums against the rest FF2 {b_ff2:6.1f}  ours MAME {b_mame:6.1f} '
              f'board {b_brd:6.1f}  hot: MAME {b_mame - b_ff2:+5.1f} board {b_brd - b_ff2:+5.1f} dB'
              + (f'  (voices on both: {out[n]["both"]})' if out[n]['both'] else ''), flush=True)
        for v in voices:
            if kind[v] != 'pitched':
                p = per[v]
                print(f'    voice {v} ({kind[v]}): share FF2 {p["ff2"]:6.1f} MAME {p["mame"]:6.1f} '
                      f'board {p["board"]:6.1f}  board - FF2 {p["board"] - p["ff2"]:+5.1f}', flush=True)
        json.dump(out, open(os.path.join(work, 'board_mix.json'), 'w'), indent=1)


def main():
    a = sys.argv[1:]
    if a and a[0] == 'gain':
        gain(a[1:])
    elif a and a[0] == 'songs':
        songs(a[1:])
    else:
        raise SystemExit(__doc__)


if __name__ == '__main__':
    main()
