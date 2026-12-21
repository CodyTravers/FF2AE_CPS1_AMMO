"""FF2 song 17 (stages_2p seg19-22), arrangement A's style (tools/m5/arr_auto.py). Voices: 0
kick/snare (21, 22), 1 and 6 bass in unison (31, detuned), 2 and 3 melody (16, 20, 18, 15), 4
pluck (16), 5 hats, 7 pad (26) with toms and crash."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_auto  # noqa: E402

# levels from tools/m5/song_levels.py against FF2's voices (s17_seg20 state, one loop; seg19's .spc is silent)
ATT = {1: 3, 2: 5, 3: 6, 4: 10, 6: 2, 7: 3}
OKI_ATT = {0: 1, 4: 4, 5: 5, 7: -1}
# OKI_ATT on the board's mix (tools/m5/board_relevel.py, two rounds: the drum voices lowered by {0: 2, 4: 3, 5: 2} steps from
# {0: -1, 4: 1, 5: 3, 7: -1}, the fit in MAME's mix)
FM_SHIFT = 0
# master level (dB) for FF2's song-to-song loudness (tools/m5/song_loudness.py, stage 1 = 0)
MASTER = 6.7
# FF2's unison doublings are detuned ($0C): keep the chorus
DETUNE = True


def make(song):
    return arr_auto.make(song, master=MASTER, detune=DETUNE, att=ATT, oki_att=OKI_ATT, fm_shift=FM_SHIFT)
