#!/usr/bin/env python3
"""An .spc that starts one FF2 song from its beginning (milestone 5 references for songs no save
state plays, and for one-shot songs a state only catches part-way). FF2's SPC700 driver takes a
command on port 0 ($F4): $F0-$FF jump through the table at ARAM $0511 (tools/re/dis_spc700.py on
out/m5/driver_aram.bin): $F9 receives an upload, $FA receives one and then starts the music at
$0D1F, $FB starts the music already at $0D1F without an upload ($056A: $A0 = $0D1F, then $0570:
music off, the 8 voice pointers from $0D20). So: a state's .spc (driver running) with song block
N's bytes in the song area ($0D20-$189F, from out/m5/romsongs/sNN.ram, which holds block N at
$0D20 on the driver ARAM rebuilt from the ROM) and $FB in the port 0 input. The driver reads the
port, runs the command and clears the port ($F1 = $31). A base state stopped inside the port
routine ($043E-$045C: about to write $F1 = $31) would clear the command before it is read, so
such a base is refused (e.g. stages_2p seg32's .spc, PC $0449); stages_2p seg34's (PC $0CA7)
works.

usage: song_spc.py <base.spc> <song n> <out.spc> [romsongs dir]
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
AREA = (0x0D20, 0x18A0)
CMD_START = 0xFB


def main():
    a = sys.argv[1:]
    base, n, out = a[0], int(a[1]), a[2]
    d = a[3] if len(a) > 3 else os.path.join(HERE, '..', '..', 'out', 'm5', 'romsongs')
    spc = bytearray(open(base, 'rb').read())
    pc = spc[0x25] | spc[0x26] << 8
    if 0x043E <= pc < 0x045D:
        raise SystemExit(f'base PC ${pc:04X} is in the port routine: its $F1 write clears the command')
    ram = open(os.path.join(d, f's{n:02d}.ram'), 'rb').read()
    spc[0x100 + AREA[0]:0x100 + AREA[1]] = ram[AREA[0]:AREA[1]]
    spc[0x100 + 0xF4] = CMD_START
    open(out, 'wb').write(spc)
    print(f'{out}: song {n} at ${AREA[0]:04X}, port 0 = ${CMD_START:02X}')


if __name__ == '__main__':
    main()
