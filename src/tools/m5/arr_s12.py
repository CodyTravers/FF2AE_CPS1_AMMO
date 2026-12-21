"""FF2 song 12 (looping, an 8 s loop), arrangement A's style (tools/m5/arr_auto.py). Voices: 0
kick/snare, 1 crash and hats, 2 bass (29) with a few drums, 3 bass (28), 4 pad (26), 5 and
6 strings in fourths (20), 7 hits (13) and strings."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_auto  # noqa: E402

# levels from tools/m5/song_levels.py against FF2's voices (tools/m5/song_spc.py start)
ATT = {2: 27, 3: 22, 4: 18, 5: 19, 6: 19, 7: 13}
OKI_ATT = {0: 3, 1: 4, 2: 8, 7: 4}   # voice 1 (crash, hats) at its own attenuation on its shared channel (CYMBAL_WINS)
# OKI_ATT on the board's mix (tools/m5/board_relevel.py: the drum voices lowered by {0: 1, 1: 2, 2: 2, 7: 1} steps from
# {0: 2, 1: 2, 2: 6, 7: 3}, the fit in MAME's mix)
FM_SHIFT = 0
# master level (dB) for FF2's song-to-song loudness (tools/m5/song_loudness.py, stage 1 = 0)
MASTER = 15.1
# no melodic lead to echo (no program 15 or 19)
ECHO = False
# OKI 1 holds voice 2's few kicks and snares (a flam 3 ticks after voice 0's) with voice 1's
# crash: the crash keeps its tail (option (b))
CYMBAL_WINS = (27,)


def make(song):
    return arr_auto.make(song, master=MASTER, echo=ECHO, att=ATT, oki_att=OKI_ATT, fm_shift=FM_SHIFT,
                         cymbal_wins=CYMBAL_WINS)
