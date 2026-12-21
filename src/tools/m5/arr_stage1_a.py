"""Stage 1 (Hong Kong) theme, arrangement A: punchy, bright Capcom arcade.

FF2 song 1, voices: 0 drums (kick 21, snare 22, toms 23), 1 and 2 lead in octaves (15, 16, 19,
20), 3, 5, 6 the power-chord guitar riff (18; voice 6 also hats 24 and toms 23), 4 bass (28),
7 crash (27) and kick accents (21).

YM2151: 0 bass, 1 lead, 2 lead an octave down, 3-5 guitar (root, fifth/octave, low root),
6 toms, 7 lead echo (a 1/16 later, quieter). OKI: 0 kick, 1 snare, 2 hats, 3 crash.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from patches import P  # noqa: E402

PATCHES = {k: P[k] for k in ('bass_punch', 'lead_brass', 'lead_saw', 'pluck', 'strings',
                             'guitar_dist', 'fm_tom')}
PITCH = {19: 12, 24: 12}
VOLUME = 'follow'

LEAD = {19: 'lead_brass', 15: 'lead_saw', 16: 'pluck', 20: 'strings'}
GTR = {18: 'guitar_dist', 15: 'lead_brass'}

# LFO: triangle at about 6.5 Hz, moderate pitch depth (the leads use PMS 2-3)
INIT = [(0x18, 0xCD), (0x19, 0x80 | 0x0C), (0x19, 0x00), (0x1B, 0x02)]


def drum(n):
    p, k = n['prog'], n['key']
    if p == 21:
        return ('kick', 2)
    if p == 22:
        return ('snare', 0)
    return None


def hats(n):
    if n['prog'] != 24:
        return None
    return {62: ('hat_c', 1), 63: ('hat_o', 1), 60: ('hat_c', 0)}.get(n['key'], ('hat_c', 1))


def crash(n):
    if n['prog'] == 27:
        return ('crash', 0)
    return None


def kick7(n):
    return ('kick', 2) if n['prog'] == 21 else None


def is_tom(n):
    return n['prog'] == 23


CHANNELS = [
    {'type': 'fm', 'hw': 0, 'src': 4, 'patch': {28: 'bass_punch', 'default': 'bass_punch'},
     'att': 3, 'transpose': 12},
    {'type': 'fm', 'hw': 1, 'src': 1, 'patch': LEAD, 'att': 0},
    {'type': 'fm', 'hw': 2, 'src': 2, 'patch': LEAD, 'att': 6, 'kf': 6},
    {'type': 'fm', 'hw': 3, 'src': 3, 'patch': GTR, 'att': 6},
    {'type': 'fm', 'hw': 4, 'src': 5, 'patch': GTR, 'att': 8, 'kf': 4},
    {'type': 'fm', 'hw': 5, 'src': 6, 'patch': {18: 'guitar_dist'}, 'att': 7},
    {'type': 'fm', 'hw': 6, 'src': [0, 6], 'patch': {23: 'fm_tom'}, 'att': 7, 'keep': is_tom},
    {'type': 'fm', 'hw': 7, 'src': 1, 'patch': LEAD, 'att': 14, 'delay': 12, 'kf': 10},
    {'type': 'oki', 'hw': 0, 'src': [0, 7], 'map': lambda n: drum(n) if n['prog'] == 21 else None},
    {'type': 'oki', 'hw': 1, 'src': [0], 'map': lambda n: drum(n) if n['prog'] == 22 else None},
    {'type': 'oki', 'hw': 2, 'src': [6], 'map': hats},
    {'type': 'oki', 'hw': 3, 'src': [7], 'map': crash},
]
