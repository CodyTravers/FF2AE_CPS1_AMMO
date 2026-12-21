"""Stage 1 (Hong Kong) theme, arrangement B: warmer, closer in character to the SNES.

Same channel plan as A (tools/m5/arr_stage1_a.py) with softer voices: the bass in the SNES
octave, a crunch guitar instead of the overdriven one, a mellow lead, and the lead echo at the
SNES echo delay (48 ms, 7 ticks) instead of a 1/16.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_stage1_a as A  # noqa: E402
from patches import P  # noqa: E402

PATCHES = {k: P[k] for k in ('bass_warm', 'lead_soft', 'pluck', 'strings', 'guitar_crunch',
                             'fm_tom')}
PITCH = A.PITCH
VOLUME = 'follow'
INIT = [(0x18, 0xC8), (0x19, 0x80 | 0x0A), (0x19, 0x00), (0x1B, 0x02)]

LEAD = {19: 'lead_soft', 15: 'lead_soft', 16: 'pluck', 20: 'strings'}
GTR = {18: 'guitar_crunch', 15: 'lead_soft'}


def drum(n):
    return {21: ('kick_soft', 3), 22: ('snare_soft', 0)}.get(n['prog'])


CHANNELS = [
    {'type': 'fm', 'hw': 0, 'src': 4, 'patch': {28: 'bass_warm', 'default': 'bass_warm'}, 'att': 7},
    {'type': 'fm', 'hw': 1, 'src': 1, 'patch': LEAD, 'att': 0},
    {'type': 'fm', 'hw': 2, 'src': 2, 'patch': LEAD, 'att': 6, 'kf': 6},
    {'type': 'fm', 'hw': 3, 'src': 3, 'patch': GTR, 'att': 2},
    {'type': 'fm', 'hw': 4, 'src': 5, 'patch': GTR, 'att': 4, 'kf': 4},
    {'type': 'fm', 'hw': 5, 'src': 6, 'patch': {18: 'guitar_crunch'}, 'att': 3},
    {'type': 'fm', 'hw': 6, 'src': [0, 6], 'patch': {23: 'fm_tom'}, 'att': 8, 'keep': A.is_tom},
    {'type': 'fm', 'hw': 7, 'src': 1, 'patch': LEAD, 'att': 14, 'delay': 7, 'kf': 12},
    {'type': 'oki', 'hw': 0, 'src': [0, 7], 'map': lambda n: drum(n) if n['prog'] == 21 else None},
    {'type': 'oki', 'hw': 1, 'src': [0], 'map': lambda n: drum(n) if n['prog'] == 22 else None},
    {'type': 'oki', 'hw': 2, 'src': [6], 'map': lambda n: (lambda r: (r[0], r[1] + 1) if r else None)(A.hats(n))},
    {'type': 'oki', 'hw': 3, 'src': [7], 'map': lambda n: ('crash', 2) if n['prog'] == 27 else None},
]
