"""FF2 song 16 (looping, a 15 s loop), arrangement A's style (tools/m5/arr_auto.py). Voices: 0
toms and crash, 1 kick/snare/toms, 2 bass (31) with a few lead notes (15), 3 pad (26) and
guitar, 4-6 guitar, bass, strings (18, 31, 20), 7 ticks and hats."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_auto  # noqa: E402

# levels from tools/m5/song_levels.py against FF2's voices (tools/m5/song_spc.py start)
ATT = {2: 2, 3: 4, 4: 1, 5: 8, 6: 4}
OKI_ATT = {0: 2, 1: 2, 7: 4}
# OKI_ATT on the board's mix (tools/m5/board_relevel.py, two rounds: the drum voices lowered by {0: 3, 1: 2, 7: 2} steps from
# {0: -1, 7: 2}, the fit in MAME's mix)
FM_SHIFT = 0
# master level (dB) for FF2's song-to-song loudness (tools/m5/song_loudness.py, stage 1 = 0)
MASTER = 7.0
# the voice with program 15 is mostly bass (31): no melodic lead to echo
ECHO = False


def make(song):
    return arr_auto.make(song, master=MASTER, echo=ECHO, att=ATT, oki_att=OKI_ATT, fm_shift=FM_SHIFT)
