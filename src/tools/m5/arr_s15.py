"""FF2 song 15 (one-shot, 10 s), arrangement A's style (tools/m5/arr_auto.py). Voices: 0 bass
(31), 1 lead (19; echo), 2-4 strings chords (20), 5 chords (12, 17), 6 drums, 7 ticks, hats,
crash."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_auto  # noqa: E402

# levels from tools/m5/song_levels.py against FF2's voices (tools/m5/song_spc.py start)
ATT = {0: 23, 1: 24, 2: 20, 3: 21, 4: 21, 5: 24}
OKI_ATT = {1: 10, 6: 7, 7: 7}
# OKI_ATT on the board's mix (tools/m5/board_relevel.py, two rounds: the drum voices lowered by {1: 5, 6: 2, 7: 2} steps from
# {1: 5, 6: 5, 7: 5}, the fit in MAME's mix)
FM_SHIFT = 0
# master level (dB) for FF2's song-to-song loudness (tools/m5/song_loudness.py, stage 1 = 0)
MASTER = 21.0
ECHO = True


def make(song):
    return arr_auto.make(song, master=MASTER, echo=ECHO, att=ATT, oki_att=OKI_ATT, fm_shift=FM_SHIFT)
