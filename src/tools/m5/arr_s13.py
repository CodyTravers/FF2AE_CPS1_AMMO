"""FF2 song 13 (a 2.6 s jingle), arrangement A's style (tools/m5/arr_auto.py). Voices: 0
drums, 1, 2, 5, 6, 7 strings (20), 3 and 4 bass in unison (31)."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_auto  # noqa: E402

# levels from tools/m5/song_levels.py against FF2's voices (tools/m5/song_spc.py start)
ATT = {1: 4, 2: 4, 3: 4, 4: 3, 5: 2, 6: 4, 7: 4}
OKI_ATT = {0: 1}
# OKI_ATT on the board's mix (tools/m5/board_relevel.py: the drum voices lowered by {0: 2} steps from
# {0: -1}, the fit in MAME's mix)
FM_SHIFT = 0
# master level (dB) for FF2's song-to-song loudness (tools/m5/song_loudness.py, stage 1 = 0)
MASTER = 3.3
# FF2's voice shares (dB, tools/m5/song_levels.py): the quietest parts sit on the FM effects'
# channels (7, then 6)
LEVELS = {0: -5.5, 1: -8.9, 2: -8.5, 3: -11.8, 4: -11.7, 5: -8.6, 6: -10.0, 7: -11.3}
# no melodic lead to echo (no program 15 or 19)
ECHO = False


def make(song):
    return arr_auto.make(song, master=MASTER, levels=LEVELS, echo=ECHO, att=ATT, oki_att=OKI_ATT, fm_shift=FM_SHIFT)
