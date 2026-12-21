"""FF2 song 8 (a one-shot, stages_2p seg27), arrangement A's style (tools/m5/arr_auto.py).
Voices: 0 and 2 lead (15, 16, 18, 20), 1 second part (16, 18, 20), 3 bass (28), 4 kick,
snare, toms (21-23), 5 crash (27), 6 toms, hats, crash (23, 24, 27), 7 bass (31)."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_auto  # noqa: E402

# levels from tools/m5/song_levels.py against FF2's voices (s8_seg27 state, 32 s)
ATT = {0: 18, 1: 18, 2: 20, 3: 21, 7: 23}
OKI_ATT = {4: 6, 5: 5, 6: 7}
# OKI_ATT on the board's mix (tools/m5/board_relevel.py, two rounds: the drum voices lowered by {4: 2, 5: 3, 6: 2} steps from
# {4: 4, 5: 2, 6: 5}, the fit in MAME's mix)
FM_SHIFT = 0
# master level (dB) for FF2's song-to-song loudness (tools/m5/song_loudness.py, stage 1 = 0)
MASTER = 17.0


def make(song):
    return arr_auto.make(song, master=MASTER, att=ATT, oki_att=OKI_ATT, fm_shift=FM_SHIFT)
