"""FF2 song 11 (a 3 s jingle), arrangement A's style (tools/m5/arr_auto.py). Voices: 0 and 2
lead (19), 1 and 5 bass (31), 3 and 4 drums, 6 and 7 strings (20)."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_auto  # noqa: E402

# levels from tools/m5/song_levels.py against FF2's voices (tools/m5/song_spc.py start)
ATT = {0: 0, 1: -1, 2: 1, 5: -1, 6: 2, 7: 1}
OKI_ATT = {3: 0, 4: 0}
# OKI_ATT on the board's mix (tools/m5/board_relevel.py, two rounds: the drum voices lowered by {3: 2, 4: 2} steps from
# {3: -2, 4: -2}, the fit in MAME's mix)
FM_SHIFT = 0
# master level (dB) for FF2's song-to-song loudness (tools/m5/song_loudness.py, stage 1 = 0)
MASTER = -1.7
ECHO = True


def make(song):
    return arr_auto.make(song, master=MASTER, echo=ECHO, att=ATT, oki_att=OKI_ATT, fm_shift=FM_SHIFT)
