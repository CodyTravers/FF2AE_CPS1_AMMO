#!/usr/bin/env python3
"""Pack a megaman-layout ROM set (a directory or a zip of megaman's MAME file names) as a Darksoft CPS-1 Multi
game folder.

usage: python3 -I pack_darksoft.py <set dir or zip> <out folder> [<name shown on the multi's LCD>]

The folder goes inside the SD card's games/ folder. Its files (layout checked byte for byte against the Mega Man
folder of Darksoft's own packs, built from MAME's megaman set):
- maincpu.03: the three 512 KB program files concatenated as they are in the MAME set (rcmu_23b, rcmu_22b,
  rcmu_21a; no byte swap);
- gfx.01 / gfx.02: the sixteen 512 KB graphics files concatenated as they are, each file the ROMs of one 16-bit
  half of the 32-bit pair: gfx.01 = rcm_01, 03, 05, 07, 10, 12, 14, 16; gfx.02 = rcm_02, 04, 06, 08, 11, 13, 15, 17;
- z80.06: the 64 KB Z80 program with each byte followed by a zero byte (128 KB);
- oki.05: rcm_18 then rcm_19 (256 KB), each byte followed by a zero byte (512 KB);
- config "1" (the RCM63B graphics PAL), enckey "B21", an empty dash file (12 MHz board), name.
"""
import os
import sys
import zipfile

PROGRAM = ("rcmu_23b.8f", "rcmu_22b.7f", "rcmu_21a.6f")
GFX_01 = ("rcm_01.3a", "rcm_03.5a", "rcm_05.7a", "rcm_07.9a", "rcm_10.3c", "rcm_12.5c", "rcm_14.7c", "rcm_16.9c")
GFX_02 = ("rcm_02.4a", "rcm_04.6a", "rcm_06.8a", "rcm_08.10a", "rcm_11.4c", "rcm_13.6c", "rcm_15.8c", "rcm_17.10c")
Z80, OKI = "rcm_09.11a", ("rcm_18.11c", "rcm_19.12c")
SIZES = {"maincpu.03": 0x180000, "gfx.01": 0x400000, "gfx.02": 0x400000, "z80.06": 0x20000, "oki.05": 0x80000}


def reader(src):
    if os.path.isdir(src):
        return lambda n: open(os.path.join(src, n), "rb").read()
    z = zipfile.ZipFile(src)
    return z.read


def widen(data):
    """Each byte followed by a zero byte."""
    out = bytearray(2 * len(data))
    out[0::2] = data
    return bytes(out)


def main():
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    rd = reader(sys.argv[1])
    out = sys.argv[2]
    name = sys.argv[3] if len(sys.argv) == 4 else "Final Fight 2 AE"
    files = {
        "maincpu.03": b"".join(rd(n) for n in PROGRAM),
        "gfx.01": b"".join(rd(n) for n in GFX_01),
        "gfx.02": b"".join(rd(n) for n in GFX_02),
        "z80.06": widen(rd(Z80)),
        "oki.05": widen(b"".join(rd(n) for n in OKI)),
    }
    for f, size in SIZES.items():
        if len(files[f]) != size:
            sys.exit(f"{f}: {len(files[f]):#x} bytes, want {size:#x}")
    os.makedirs(out, exist_ok=True)
    for f, data in files.items():
        with open(os.path.join(out, f), "wb") as fh:
            fh.write(data)
    for f, text in (("config", "1"), ("enckey", "B21"), ("dash", ""), ("name", name)):
        with open(os.path.join(out, f), "w") as fh:
            fh.write(text)
    print(f"{out}: Darksoft CPS-1 Multi folder ({name})")


if __name__ == "__main__":
    main()
