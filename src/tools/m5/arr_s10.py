"""FF2 song 10 (stages_2p seg50), arrangement A's style (tools/m5/arr_auto.py). Voices: 0 bass
(29), 1 and 5 lead (32, 17; voice 5 is voice 1 eight ticks later), 2 and 3 harmony (32), 4
pluck (16), 6 accents (12, 32; kick, snare), 7 hats."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_auto  # noqa: E402

# levels from tools/m5/song_levels.py against FF2's voices (s10_seg50 state, one loop)
ATT = {0: 19, 1: 23, 2: 22, 3: 22, 4: 22, 5: 23, 6: 29}
# FF2's voice 5 already plays voice 1 eight ticks later (its own echo): no echo channel
ECHO = False
OKI_ATT = {6: 3, 7: 8}
FM_SHIFT = 0
# master level (dB) for FF2's song-to-song loudness (tools/m5/song_loudness.py, stage 1 = 0)
MASTER = 19.5
# FF2's voice shares (dB, tools/m5/song_levels.py): the quietest parts sit on the FM effects'
# channels (7, then 6)
LEVELS = {0: -10.2, 1: -7.1, 2: -6.5, 3: -8.5, 4: -9.1, 5: -6.8, 6: -19.8, 7: -27.9}
# FF2's unison doublings are detuned ($0C): keep the chorus
DETUNE = True


def make(song):
    return arr_auto.make(song, master=MASTER, levels=LEVELS, detune=DETUNE, echo=ECHO, att=ATT, oki_att=OKI_ATT, fm_shift=FM_SHIFT)
