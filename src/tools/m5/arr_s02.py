"""FF2 song 2 (chain_2p_5kh seg17-22), arrangement A's style (tools/m5/arr_auto.py). Voices:
0 lead (19, 20, 17, 12), 1 second part (16, 18, 20, 17, 12), 2 kick/snare (21, 22), 3 bass
(29), 4 hats and crash (24, 27), 5 guitar/arpeggio (16, 17, 18, 20), 6-7 unused."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_auto  # noqa: E402

# levels from tools/m5/song_levels.py against FF2's voices (s2_seg17 state, 90 s)
ATT = {0: 5, 1: 3, 3: 3, 5: 4}
OKI_ATT = {2: 2, 4: 2}
# OKI_ATT on the board's mix (tools/m5/board_relevel.py, two rounds: the drum voices lowered by {2: 2, 4: 2} steps from
# {}, the fit in MAME's mix)
FM_SHIFT = 0
# master level (dB) for FF2's song-to-song loudness (tools/m5/song_loudness.py, stage 1 = 0)
MASTER = 2.4


def make(song):
    return arr_auto.make(song, master=MASTER, att=ATT, oki_att=OKI_ATT, fm_shift=FM_SHIFT)
