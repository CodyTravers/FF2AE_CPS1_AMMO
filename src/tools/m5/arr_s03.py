"""FF2 song 3 (after stage 1's first areas: chain_2p_5k seg7-14), arrangement A's style
(tools/m5/arr_auto.py). Voices: 0 bass (29), 1 kick/snare (21, 22), 2 and 3 melody (15, 17,
20), 4 pad (20), 5 hats and tick (24, 25), 6 guitar (18), 7 unused."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_auto  # noqa: E402

# levels from tools/m5/song_levels.py against FF2's voices (s3_seg7 state, 90 s)
ATT = {0: 11, 2: 8, 3: 9, 4: 10, 6: 18}
OKI_ATT = {1: -5, 5: 5}
# OKI_ATT on the board's mix (tools/m5/board_relevel.py: the drum voices lowered by {5: 2} steps from
# {1: -5, 5: 3}, the fit in MAME's mix)
FM_SHIFT = 0
# master level (dB) for FF2's song-to-song loudness (tools/m5/song_loudness.py, stage 1 = 0)
MASTER = 7.9


def make(song):
    return arr_auto.make(song, master=MASTER, att=ATT, oki_att=OKI_ATT, fm_shift=FM_SHIFT)
