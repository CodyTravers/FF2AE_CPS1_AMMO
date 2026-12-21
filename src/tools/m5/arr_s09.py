"""FF2 song 9 (one-shot, 22 s), arrangement A's style (tools/m5/arr_auto.py). Voices: 0 pluck
(16) with voice 1 its copy six ticks later and voice 2 an octave up (34), 3 and 4 bass in
unison (28, 29), 6 bass an octave up.

With the first bass fits the basses played at attenuation 0 and still sat under FF2's share once
the song had FF2's level (tools/m5/song_loudness.py), so the two free FM channels double them in
unison (same patch, same
key, no detune: the YM2151 resets an operator's phase at key-on, so a copy keyed in the same
update adds in phase, about +6 dB): FM 6 voice 6's octave bass, FM 7 voice 3 (with voice 4
already its unison, a third copy). FM effects take FM 7, then 6 (tools/m5/z80/driver.c), so an
effect takes a doubling, never a part; the part's patch comes back at its next key-on."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_auto  # noqa: E402

# levels from tools/m5/song_levels.py against FF2's voices (tools/m5/song_spc.py start)
ATT = {0: 29, 1: 28, 2: 30, 3: 31, 4: 26, 6: 29}   # level_fit.py --start (22 s), the refit basses (fmfit --low)
OKI_ATT = {}
FM_SHIFT = 0
# master level (dB) for FF2's song-to-song loudness (tools/m5/song_loudness.py, stage 1 = 0)
MASTER = 25.6
# FF2 doubles its own parts (voice 1 = voice 0 six ticks later, voices 3 and 4 in unison)
ECHO = False
# {free FM channel: SNES voice it doubles in unison}
DOUBLE = {6: 6, 7: 3}


def make(song):
    arr = arr_auto.make(song, master=MASTER, echo=ECHO, att=ATT, oki_att=OKI_ATT, fm_shift=FM_SHIFT)
    used = {c['hw'] for c in arr.CHANNELS if c['type'] == 'fm'}
    for hw, v in DOUBLE.items():
        assert hw not in used
        base = next(c for c in arr.CHANNELS if c['type'] == 'fm' and c['src'] == v)
        arr.CHANNELS.append(dict(base, hw=hw))
    return arr
