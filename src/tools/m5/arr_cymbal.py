"""Stage 1's crash cymbal alone (sequence voice 7, program 27) on OKI channel 3, as in
arrangement A: for comparing crash candidates on the real driver."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arr_stage1_a as A  # noqa: E402

PATCHES = {'fm_tom': A.P['fm_tom']}
PITCH = A.PITCH
VOLUME = 'follow'
INIT = []
CHANNELS = [{'type': 'oki', 'hw': 3, 'src': [7], 'map': A.crash}]
