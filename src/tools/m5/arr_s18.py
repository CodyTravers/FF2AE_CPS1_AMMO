"""FF2 song 18 (one-shot, 68 s; stages_2p seg51-52, game over), arrangement A's style
(tools/m5/arr_auto.py). Voices: 0 and 1 lead (19), 2, 6, 7 strings (20; 6 and 7 in fifths),
3 bass (30), 4 kick/snare/toms, 5 hats and crash."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_auto  # noqa: E402

# levels from tools/m5/song_levels.py against FF2's voices (start_s18 .spc from tools/m5/song_spc.py, whole song)
ATT = {0: 9, 1: 9, 2: 7, 3: 10, 6: 2, 7: 2}
OKI_ATT = {4: 3, 5: 2}
# OKI_ATT on the board's mix (tools/m5/board_relevel.py, two rounds: the drum voices lowered by {4: 2} steps from
# {4: 1, 5: 2}, the fit in MAME's mix)
FM_SHIFT = 0
# master level (dB) for FF2's song-to-song loudness (tools/m5/song_loudness.py, stage 1 = 0)
MASTER = 9.8


def make(song):
    return arr_auto.make(song, master=MASTER, att=ATT, oki_att=OKI_ATT, fm_shift=FM_SHIFT)
