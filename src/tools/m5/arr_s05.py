"""FF2 song 5 (stages_2p seg28-31, the bonus stage), arrangement A's style (tools/m5/arr_auto.py).
Voices: 0 and 6 melody (19, 20, 17), 1 and 5 guitar (18), 2 kick/snare/toms (21-23), 3 and 7
bass (31; voice 7 is voice 3 six ticks later, detuned), 4 hats, crash, hits (13, 24, 27)."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_auto  # noqa: E402

# levels from tools/m5/song_levels.py against FF2's voices (s5_seg28 state, one loop)
ATT = {0: 25, 1: 25, 3: 27, 5: 25, 6: 25, 7: 26}
OKI_ATT = {2: 6, 4: 7}
# OKI_ATT on the board's mix (tools/m5/board_relevel.py: the drum voices lowered by {2: 1, 4: 1} steps from
# {2: 5, 4: 6}, the fit in MAME's mix)
FM_SHIFT = 0
# master level (dB) for FF2's song-to-song loudness (tools/m5/song_loudness.py, stage 1 = 0)
MASTER = 21.6
# FF2's unison doublings are detuned ($0C): keep the chorus
DETUNE = True


def make(song):
    return arr_auto.make(song, master=MASTER, detune=DETUNE, att=ATT, oki_att=OKI_ATT, fm_shift=FM_SHIFT)
