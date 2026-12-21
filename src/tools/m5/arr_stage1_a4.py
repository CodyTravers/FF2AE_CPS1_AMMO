"""Stage 1 (Hong Kong) theme, arrangement A4: A's FM parts with FF2's own drums converted to
the OKI (tools/m5/oki_conv.py kit), one OKI channel per SNES drum voice as the SNES cuts them:
OKI 0 voice 0 (kick, snare, toms), OKI 1 voice 6 (hats, toms), OKI 2 voice 7 (crash, kick
accents); OKI 3 is left to the effects (docs/m5_sound.md, OKI channel policy). The FM tom
channel of A is not used. FM: every program on its fitted patch (tools/m5/patches_fit.py;
arr_auto.HAND_PATCHES = True restores A's hand patches for 15, 16,
18, 19, 28), the bass at FF2's octave (arr_auto.BASS_OCT).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_auto  # noqa: E402
import arr_stage1_a as A  # noqa: E402
from patches_fit import P as PF  # noqa: E402

if arr_auto.HAND_PATCHES:
    PATCHES = {k: v for k, v in A.PATCHES.items() if k not in ('fm_tom', 'strings')}
    PATCHES['fit_20'] = PF['fit_20']
    FITTED = {20: 'fit_20'}
else:
    # every pitched program on its fitted patch (arr_auto.HAND_PATCHES)
    PATCHES = {f'fit_{p}': PF[f'fit_{p}'] for p in (15, 16, 18, 19, 20, 28)}
    FITTED = {p: f'fit_{p}' for p in (15, 16, 18, 19, 20, 28)}
# the fitted patches' per-program levels (tools/m5/prog_att.py)
PROG_ATT = {} if arr_auto.HAND_PATCHES else arr_auto.PROG_ATT
# FM base attenuation per hardware channel over A's (levels against FF2: tools/m5/song_levels.py)
ATT = {1: 4, 2: 4, 3: 5, 4: 3, 5: 9, 7: 18}


def refit(spec):
    pt = spec['patch']
    if isinstance(pt, dict):
        new = {k: FITTED.get(k, v) for k, v in pt.items() if k != 'default'}
        if 'default' in pt:
            new['default'] = FITTED.get(28, pt['default']) if spec.get('src') == 4 else pt['default']
        spec = dict(spec, patch=new)
    if spec['hw'] in ATT:
        spec = dict(spec, att=ATT[spec['hw']])
    if spec.get('src') == 4:
        # the bass (program 28): the octave switch shared with every song (arr_auto.BASS_OCT)
        spec = dict(spec, transpose=arr_auto.BASS_OCT)
    return spec
PITCH = A.PITCH
VOLUME = 'follow'
INIT = A.INIT
UNPITCHED = (13, 21, 22, 23, 24, 25, 27)
# mix offsets (OKI steps of about 3 dB) over the kit's restored levels
DRUM_ATT = -1
HAT_ATT = 2
CYM_ATT = -3
# per SNES voice on the board's mix (tools/m5/board_relevel.py; the three above are MAME's mix fit)
BOARD_ATT = {0: 1, 6: 2, 7: 2}


def drums(att):
    return lambda n: ('auto', att) if n['prog'] in UNPITCHED else None


CHANNELS = [refit(c) for c in A.CHANNELS if c['type'] == 'fm' and c['hw'] != 6] + [
    {'type': 'oki', 'hw': 0, 'src': [0], 'map': drums(DRUM_ATT + BOARD_ATT[0])},
    {'type': 'oki', 'hw': 1, 'src': [6], 'map': lambda n: ('auto', (HAT_ATT if n['prog'] == 24 else DRUM_ATT)
     + BOARD_ATT[6]) if n['prog'] in UNPITCHED else None},
    {'type': 'oki', 'hw': 2, 'src': [7], 'map': lambda n: ('auto', (CYM_ATT if n['prog'] == 27 else DRUM_ATT)
     + BOARD_ATT[7]) if n['prog'] in UNPITCHED else None},
]
