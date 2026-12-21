#!/usr/bin/env python3
"""Turns a Mesen 2 save state of FF2 into the SPC700 state: the 64 KB ARAM, the DSP registers
and a standard .spc file (SNES-SPC700 Sound File Data v0.30) that any SPC player, e.g.
ffmpeg's libgme demuxer, can play. The song then plays on its own, without sound effects
(the 65816 that sends them is not part of an SPC).

Mesen's state: a header, a zlib screenshot, the ROM name, then the zlib-compressed
emulator state as "<key>\\0<uint32 length><data>" records (keys like spc.ram, spc.dsp.regs).

usage: mss_spc.py <state.mss> <out prefix>   writes <prefix>.ram, <prefix>.dsp, <prefix>.spc
"""
import struct
import sys
import zlib


def load_state(path):
    d = open(path, 'rb').read()
    i = d.index(b'\x78\x01')
    z = zlib.decompressobj()
    z.decompress(d[i:])
    rest = z.unused_data
    j = rest.index(b'\x78\x01', 16)
    return zlib.decompress(rest[j:])


def field(raw, key):
    k = key.encode() + b'\x00'
    i = raw.index(k) + len(k)
    n = struct.unpack_from('<I', raw, i)[0]
    return raw[i + 4:i + 4 + n]


def main():
    raw = load_state(sys.argv[1])
    out = sys.argv[2]
    b = lambda k: field(raw, k)[0]
    ram = bytearray(field(raw, 'spc.ram'))
    dsp = field(raw, 'spc.dsp.regs')
    open(out + '.ram', 'wb').write(ram)
    open(out + '.dsp', 'wb').write(dsp)
    # I/O registers as an SPC player expects them in RAM $F0-$FF
    io = ram
    io[0xF1] = (b('spc.timer0.enabled') | b('spc.timer1.enabled') << 1 | b('spc.timer2.enabled') << 2 |
                (0x80 if b('spc.romEnabled') else 0))
    io[0xF2] = b('spc.dspReg')
    for i in range(4):
        io[0xF4 + i] = b(f'spc.cpuRegs[{i}]')
    io[0xF8] = b('spc.ramReg[0]')
    io[0xF9] = b('spc.ramReg[1]')
    for i in range(3):
        io[0xFA + i] = b(f'spc.timer{i}.target')
        io[0xFD + i] = b(f'spc.timer{i}.output') & 15
    pc = struct.unpack('<H', field(raw, 'spc.pc'))[0]
    hdr = bytearray(0x100)
    hdr[0:33] = b'SNES-SPC700 Sound File Data v0.30'
    hdr[33:35] = b'\x1a\x1a'
    hdr[35] = 27          # no ID666 tag
    hdr[36] = 30
    struct.pack_into('<H', hdr, 0x25, pc)
    hdr[0x27] = b('spc.a')
    hdr[0x28] = b('spc.x')
    hdr[0x29] = b('spc.y')
    hdr[0x2A] = b('spc.ps')
    hdr[0x2B] = b('spc.sp')
    with open(out + '.spc', 'wb') as f:
        f.write(hdr + bytes(io) + dsp + bytes(64) + bytes(ram[0xFFC0:0x10000]))
    print(f'pc ${pc:04X}, voice pointers', ram[0:16].hex())


if __name__ == '__main__':
    main()
