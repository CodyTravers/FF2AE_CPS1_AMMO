"""FF2 song 6 (stages_2p seg34-39), arrangement A's style (tools/m5/arr_auto.py). Voices: 0
melody (15), 1 and 5 guitar/lead in fifths (15, 18), 2 kick and hats with a few bass notes (21,
24, 27, 29), 3 guitar and bass (18, 29), 4 pad and snare (26, 22, 23, 29), 6 second melody (15;
hats, crash), 7 unused. Seven FM parts plus the echo of voice 0 on FM 7 (the effects' first
channel)."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_auto  # noqa: E402

# levels from tools/m5/song_levels.py against FF2's voices (s6_seg34 state, one loop)
ATT = {0: 7, 1: 12, 2: 18, 3: 8, 4: 5, 5: 11, 6: 6}
# the echo copies the melody (voice 0), not the harmony voice with the most notes
LEAD = 0
OKI_ATT = {0: -2, 2: 2, 4: -1, 6: -2}
# OKI_ATT on the board's mix (tools/m5/board_relevel.py, two rounds: the drum voices lowered by {2: 1, 4: 2} steps from
# {0: -2, 2: 1, 4: -3, 6: -2}, the fit in MAME's mix)
FM_SHIFT = 0
# master level (dB) for FF2's song-to-song loudness (tools/m5/song_loudness.py, stage 1 = 0)
MASTER = 3.8
# FF2's voice shares (dB, tools/m5/song_levels.py): the quietest parts sit on the FM effects'
# channels (7, then 6)
LEVELS = {0: -5.3, 1: -12.6, 2: -11.0, 3: -10.7, 4: -8.8, 5: -14.0, 6: -5.1}


def make(song):
    return arr_auto.make(song, master=MASTER, levels=LEVELS, lead=LEAD, att=ATT, oki_att=OKI_ATT, fm_shift=FM_SHIFT)
