"""FF2 song 14 (one-shot, 11 s), arrangement A's style (tools/m5/arr_auto.py). Voices: 0 bass
(30), 1 strings (20), 2 and 3 chords (12, 17), 4 lead (15, 17; echo), 5 bell (9), 6 drums,
7 hats."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_auto  # noqa: E402

# levels from tools/m5/song_levels.py against FF2's voices (tools/m5/song_spc.py start)
ATT = {0: 15, 1: 14, 2: 17, 3: 17, 4: 21, 5: 19}
OKI_ATT = {6: 5, 7: 6}
# OKI_ATT on the board's mix (tools/m5/board_relevel.py: the drum voices lowered by {6: 2, 7: 1} steps from
# {6: 3, 7: 5}, the fit in MAME's mix)
FM_SHIFT = 0
# master level (dB) for FF2's song-to-song loudness (tools/m5/song_loudness.py, stage 1 = 0)
MASTER = 15.4
ECHO = True


def make(song):
    return arr_auto.make(song, master=MASTER, echo=ECHO, att=ATT, oki_att=OKI_ATT, fm_shift=FM_SHIFT)
