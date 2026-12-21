#!/usr/bin/env python3
"""Every FF2 song block decoded from the ROM alone (milestone 5): block N placed at ARAM $0D20 on
the driver ARAM rebuilt from the ROM (tools/m5/snes_dsp.aram_from_rom), written as
<dir>/sNN.ram and decoded by tools/m5/capsnes_seq.py into <dir>/sNN.json (+ .mid). The songs'
arrangements (tools/m5/build_all.sh) read these.

usage: romsongs.py <rom.sfc> <out dir>
"""
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import catalog as ct  # noqa: E402
import snes_dsp as sd  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    rom = open(sys.argv[1], 'rb').read()
    out = sys.argv[2]
    os.makedirs(out, exist_ok=True)
    base = sd.aram_from_rom(rom)
    for i, (_, blk) in enumerate(ct.songs_from_rom(rom)):
        ram = bytearray(base)
        ram[0x0D20:0x0D20 + len(blk)] = blk
        p = os.path.join(out, f's{i:02d}')
        open(p + '.ram', 'wb').write(ram)
        subprocess.run([sys.executable, '-I', os.path.join(HERE, 'capsnes_seq.py'), p + '.ram', p],
                       check=True, stdout=subprocess.DEVNULL)
    print(f'{i + 1} songs -> {out}')


if __name__ == '__main__':
    main()
