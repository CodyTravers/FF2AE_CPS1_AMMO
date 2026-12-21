#!/usr/bin/env python3
"""The CPS-1 board's mix in the driver model (milestone 5): ymrender mixes the YM2151 and the
OKI as MAME's cps1.cpp does; on a board (jtcps1's balance, fitted to PCB recordings: jtcores
#151, #556) the OKI is louder against the FM, by the third-octave gains in BANDS
(tools/m5/board_mix.py gain, out/m5_board/board.json: about +5.5 dB to 1 kHz, +2.3 dB at 3.2 kHz, 0 dB at 4.5 kHz). Level
fits render the OKI channels and the FM channels apart and pass the OKI part through that gain
(model_render with board on, the default)."""
import os
import subprocess
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
YMRENDER = os.path.join(HERE, '..', '..', 'out', 'm5', 'bin', 'ymrender')
# (third-octave centre Hz, the OKI's gain against the FM in dB, board / MAME): MAME 0.264 against
# a MiSTer (jtcps1), the same build (ea4b60e) from power-on through the demo play, aligned at envelope
# correlation 0.952; the bands from 4 kHz up hold under -19 dB of the OKI stretches' strongest
BANDS = [
    (50.0, 6.61),
    (63.0, 5.53),
    (79.4, 5.42),
    (100.0, 5.68),
    (126.0, 5.46),
    (158.7, 5.71),
    (200.0, 6.15),
    (252.0, 6.07),
    (317.5, 6.00),
    (400.0, 6.25),
    (504.0, 5.89),
    (635.0, 5.67),
    (800.0, 5.19),
    (1007.9, 5.39),
    (1269.9, 5.01),
    (1600.0, 4.46),
    (2015.9, 4.33),
    (2539.8, 3.31),
    (3200.0, 2.34),
    (4031.7, 0.75),
    (5079.7, -0.55),
    (6400.0, -2.96),
    (8063.5, -4.29),
    (10159.4, -5.70),
    (12800.0, -7.49),
]


def board():
    return {'bands': [{'hz': h, 'gain_db': g} for h, g in BANDS]}


def board_filter(x, sr, b=None):
    """x (the OKI part in MAME's mix) as it sounds against the FM on a board."""
    b = b or board()
    hz = np.array([r['hz'] for r in b['bands']])
    gd = np.array([r['gain_db'] for r in b['bands']])
    X = np.fft.rfft(x)
    f = np.fft.rfftfreq(len(x), 1 / sr)
    g = np.interp(np.log(np.maximum(f, 1.0)), np.log(hz), gd)
    return np.fft.irfft(X * 10 ** (g / 20), len(x))


def load(path):
    sys.path.insert(0, HERE)
    import analyze as an
    return an.load(path)


def model_render(sj, oki, chans, is_oki, secs, work, tag, on_board=True):
    """The driver model's render (drvmodel.py, ymrender) of channels chans of song record sj;
    is_oki(i) tells an OKI channel. on_board: the FM and OKI channels rendered apart and the OKI
    part through board_filter; else one render in MAME's mix. Returns (samples, rate)."""
    groups = [[i for i in chans if not is_oki(i)], [i for i in chans if is_oki(i)]] if on_board else [list(chans)]
    out, sr = None, None
    for k, g in enumerate(groups):
        if not g:
            continue
        log, wav = os.path.join(work, f'{tag}_{k}.log'), os.path.join(work, f'{tag}_{k}.wav')
        env = dict(os.environ, M5_SOLO=','.join(str(i) for i in g))
        subprocess.run([sys.executable, '-I', os.path.join(HERE, 'drvmodel.py'), sj, log, str(secs)],
                       env=env, check=True)
        subprocess.run([YMRENDER, log, oki, wav, str(secs)], check=True, stdout=subprocess.DEVNULL)
        y, sr = load(wav)
        if on_board and k == 1:
            y = board_filter(y, sr)
        out = y if out is None else out[:len(y)] + y[:len(out)]
    if out is None:
        return np.zeros(int(secs * 48000)), 48000
    return out, sr
