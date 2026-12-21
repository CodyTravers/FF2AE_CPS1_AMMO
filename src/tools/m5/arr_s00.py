"""FF2 song 0 (a 3.4 s jingle), arrangement A's style (tools/m5/arr_auto.py). Voices 0-5 all
program 34 (a near-sine): 0-2 chords, 3-4 two low notes, 5 the top line (echo)."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_auto  # noqa: E402

# levels from tools/m5/song_levels.py against FF2's voices (tools/m5/song_spc.py start)
ATT = {0: 7, 1: 7, 2: 6, 3: 11, 4: 12, 5: 4}
OKI_ATT = {}
FM_SHIFT = 0
# master level (dB) for FF2's song-to-song loudness (tools/m5/song_loudness.py, stage 1 = 0)
MASTER = 2.3
ECHO = True


def make(song):
    return arr_auto.make(song, master=MASTER, echo=ECHO, att=ATT, oki_att=OKI_ATT, fm_shift=FM_SHIFT)
