"""FF2 song 7 (one-shot, 32 s), arrangement A's style (tools/m5/arr_auto.py). Voices: 0
kick/snare with a few guitar notes, 1 and 3 strings melody (20), 2 bass (29), 4 and 6
guitar (18), 7 hats and crash."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_auto  # noqa: E402

# levels from tools/m5/song_levels.py against FF2's voices (tools/m5/song_spc.py start)
ATT = {0: 10, 1: 8, 2: 9, 3: 7, 4: 14, 6: 13}
OKI_ATT = {0: 1, 7: 3}
# OKI_ATT on the board's mix (tools/m5/board_relevel.py: the drum voices lowered by {0: 1, 7: 2} steps from
# {7: 1}, the fit in MAME's mix)
FM_SHIFT = 0
# master level (dB) for FF2's song-to-song loudness (tools/m5/song_loudness.py, stage 1 = 0)
MASTER = 7.9
ECHO = True
# the echo copies the strings melody (voice 1), not the guitar with the most notes
LEAD = 1


def make(song):
    return arr_auto.make(song, master=MASTER, lead=LEAD, echo=ECHO, att=ATT, oki_att=OKI_ATT, fm_shift=FM_SHIFT)
