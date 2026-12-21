#!/usr/bin/env python3
"""Real-board sound test set for checks R1-R3 (tools/m5/z80/boardtest.c): the OKI ROM halves
with two synthesized phrases (1: a 1000 Hz sine, 1.2 s; 2: a 20 ms 2 kHz click, both at
7575.76 Hz) and the Z80 ROM from the test program's .ihx with the bank test's bytes: file
$8000 (bank 0) the YM2151 key code of C4 ($3E), file $C000 (bank 1) that of C6 ($5E).
No FF2 data.

usage: board_test.py <boardtest.ihx> <out dir>     writes rcm_09.11a, rcm_18.11c, rcm_19.12c
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import oki  # noqa: E402
import rompack  # noqa: E402

KC_BANK0, KC_BANK1 = 0x3E, 0x5E


def phrases():
    t = np.arange(int(1.2 * oki.RATE)) / oki.RATE
    sine = 0.9 * np.sin(2 * np.pi * 1000.0 * t)
    k = int(0.01 * oki.RATE)
    sine[:k] *= np.linspace(0, 1, k)
    sine[-k:] *= np.linspace(1, 0, k)
    tc = np.arange(int(0.02 * oki.RATE)) / oki.RATE
    click = 0.9 * np.sin(2 * np.pi * 2000.0 * tc) * np.exp(-tc / 0.005)
    return [oki.encode(sine), oki.encode(click)]


def main():
    ihx, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    img, end = rompack.ihx_image(ihx)
    img = bytearray(img)
    if end > 0x8000:
        raise SystemExit(f'test program too large: ends at ${end:04X}')
    img[0x8000] = KC_BANK0
    img[0xC000] = KC_BANK1
    open(os.path.join(out, 'rcm_09.11a'), 'wb').write(bytes(img[:0x10000]))
    rom, used = oki.build_rom(phrases())
    open(os.path.join(out, 'rcm_18.11c'), 'wb').write(rom[:0x20000])
    open(os.path.join(out, 'rcm_19.12c'), 'wb').write(rom[0x20000:])
    print(f'program ${end:04X} bytes, OKI {used} bytes -> {out}')


if __name__ == '__main__':
    main()
