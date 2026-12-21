"""FF2 song 4 (stages_2p seg32-33, seg44-46), arrangement A's style (tools/m5/arr_auto.py).
Voices: 0 bass (29), 1 kick (21), 2 and 6 melody an octave apart (15, 19, 20), 3 snare (22),
4 second part (18, 20, 15: role lead), 5 guitar and pad (18, 17, 20), 7 unused. Intro 39 s,
then a 37 s loop."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_auto  # noqa: E402

# levels from tools/m5/song_levels.py against FF2's voices (s4_seg32 state, one loop)
ATT = {0: 1, 2: 3, 4: 2, 5: 7, 6: 2}
OKI_ATT = {1: 0, 3: 1}
# OKI_ATT on the board's mix (tools/m5/board_relevel.py, two rounds: the drum voices lowered by {1: 2, 3: 2} steps from
# {1: -2, 3: -1}, the fit in MAME's mix)
FM_SHIFT = 0
# master level (dB) for FF2's song-to-song loudness (tools/m5/song_loudness.py, stage 1 = 0)
MASTER = 1.8


def make(song):
    return arr_auto.make(song, master=MASTER, att=ATT, oki_att=OKI_ATT, fm_shift=FM_SHIFT)
