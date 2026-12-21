#!/usr/bin/env python3
"""An .spc that plays one FF2 effect alone on the real S-DSP emulation (libgme), for the effect
comparison clips (milestone 5). Effects are sequences in the song format: an entry of FF2's
effect list (ARAM $18A2, big-endian pointers) points at a priority byte and 8 voice pointers.
Those 8 pointers are written over the music header at $0D20 and the music start ($FB on port
0, tools/m5/song_spc.py) plays the effect's voices as the music: no other voice sounds. Echo is
switched off (DSP EON $4D = 0: the base state's song had it on, the effect's own data sets none),
and the base state's own effects release their voices.
Effects with a voice-set program (37, 38) get that set's upload first (snes_dsp.voice_set;
oki_conv.VOICE_SET_OF gives the set the game plays them with).

usage: sfx_spc.py <rom.sfc> <base.spc> <effect n> <out.spc> [voice set]
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import capsnes_seq as cs  # noqa: E402
import oki_conv as oc  # noqa: E402
import snes_dsp as sd  # noqa: E402


def main():
    a = sys.argv[1:]
    rom = open(a[0], 'rb').read()
    spc = bytearray(open(a[1], 'rb').read())
    n = int(a[2])
    vs = int(a[4]) if len(a) > 4 else oc.VOICE_SET_OF.get(n)
    ram = bytes(spc[0x100:0x10100])
    if vs is not None:
        ram = sd.voice_set(ram, rom, vs)
    ram = bytearray(ram)
    h = cs.be16(ram, cs.FF2['song_list'] + 2 * n)
    if not h:
        raise SystemExit(f'effect {n}: no list entry')
    ram[0x0D20:0x0D30] = ram[h + 1:h + 17]
    ram[0xF4] = 0xFB
    # no voice held by the base state's own effects (driver masks $B7, $B8, $BA, priorities
    # $0250-$0257): the music path does not write a voice an effect holds
    ram[0xB7] = ram[0xB8] = ram[0xBA] = 0
    ram[0x0250:0x0258] = bytes(8)
    spc[0x100:0x10100] = ram
    spc[0x10100 + 0x4D] = 0
    pc = struct.unpack_from('<H', spc, 0x25)[0]
    if 0x043E <= pc < 0x045D:
        raise SystemExit(f'base PC ${pc:04X} is in the port routine')
    open(a[3], 'wb').write(spc)


if __name__ == '__main__':
    main()
