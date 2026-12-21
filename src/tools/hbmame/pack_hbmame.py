"""Make the HBMAME ff2ae set from a megaman set packed by tools/build/pack_cps1.py, and print its ROM_START.

usage: python3 -I pack_hbmame.py <megaman set dir> <out dir>

The ff2ae entry (tools/hbmame/ff2ae_entry.patch) loads megaman's program, graphics, Z80 and OKI files under
pack_cps1.py's names (no PLDs: HBMAME's CPS-1 sets load none) plus ff2ae.key, the 0x80-byte CPS-B
configuration file HBMAME reads from the set's "control" region (format: the comment at the top of HBMAME's
src/hbmame/drivers/cps1_v.cpp). ff2ae.key is megaman.key (CPS-B-21 default registers, RCM63B mapper: four
0x8000-tile banks) with in2 = 0x36, so CPS-B register 0x36 ($800176) reads the IN2 port (player 3, coin 3,
start 3). With in2 = 0 this script's bytes are HBMAME's megaman.key (CRC 9c89eb62).
The printed ROM_START carries the CRCs and SHA1s of the files written, for the entry's ROM_START.
"""
import hashlib
import os
import shutil
import sys
import zlib

PROGRAM = ("rcmu_23b.8f", "rcmu_22b.7f", "rcmu_21a.6f")
GFX = ("rcm_01.3a", "rcm_02.4a", "rcm_03.5a", "rcm_04.6a", "rcm_05.7a", "rcm_06.8a", "rcm_07.9a", "rcm_08.10a",
       "rcm_10.3c", "rcm_11.4c", "rcm_12.5c", "rcm_13.6c", "rcm_14.7c", "rcm_15.8c", "rcm_16.9c", "rcm_17.10c")
Z80, OKI = "rcm_09.11a", ("rcm_18.11c", "rcm_19.12c")
KEY = "ff2ae.key"


def cps_key(in2):
    """HBMAME .key: 0x55, CPS-B-21 default registers (cps1_v.cpp CPS_B_21_DEF), in2/in3/out2, no bootleg
    kludge or scroll offsets, bank sizes and the RCM63B mapper's ranges (type 0x0F = sprites and the three
    scroll layers, bank in bits 6-7), zero-padded to 0x80 bytes."""
    b = bytearray([0x55, 0x32, 0xFF, 0xFF, 0x00, 0x02, 0x04, 0x06, 0x26, 0x28, 0x2A, 0x2C, 0x2E, 0x30,
                   0x02, 0x04, 0x08, 0x30, 0x30, in2, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00])
    for _ in range(4):
        b += (0x8000).to_bytes(3, "little")
    for bank in range(4):
        b += bytes([0x0F | bank << 6]) + (bank * 0x8000).to_bytes(3, "little") + (bank * 0x8000 + 0x7FFF).to_bytes(3, "little")
    return bytes(b + bytes(0x80 - len(b)))


def sums(data):
    return f"CRC({zlib.crc32(data) & 0xFFFFFFFF:08x}) SHA1({hashlib.sha1(data).hexdigest()})"


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    src, out = sys.argv[1:3]
    os.makedirs(out, exist_ok=True)
    for n in PROGRAM + GFX + (Z80,) + OKI:
        shutil.copyfile(os.path.join(src, n), os.path.join(out, n))
    open(os.path.join(out, KEY), "wb").write(cps_key(0x36))
    rd = lambda n: open(os.path.join(out, n), "rb").read()
    q = lambda n: f'"{n}",'
    print("ROM_START( ff2ae )\n\tROM_REGION( CODE_SIZE, \"maincpu\", 0 )")
    for i, n in enumerate(PROGRAM):
        print(f"\tROM_LOAD16_WORD_SWAP( {q(n)} 0x{i * 0x80000:06x}, 0x80000, {sums(rd(n))} )")
    print("\n\tROM_REGION( 0x800000, \"gfx\", 0 )")
    for i, n in enumerate(GFX):
        print(f"\tROM_LOAD64_WORD( {q(n):<13} 0x{(i // 4) * 0x200000 + (i % 4) * 2:06x}, 0x80000, {sums(rd(n))} )")
    print(f"\n\tROM_REGION( 0x18000, \"audiocpu\", 0 )\n\tROM_LOAD( {q(Z80)} 0x00000, 0x08000, {sums(rd(Z80))} )"
          "\n\tROM_CONTINUE(           0x10000, 0x08000 )")
    print("\n\tROM_REGION( 0x40000, \"oki\", 0 )")
    for i, n in enumerate(OKI):
        print(f"\tROM_LOAD( {q(n)} 0x{i * 0x20000:05x}, 0x20000, {sums(rd(n))} )")
    print(f"\n\tROM_REGION( 0x80, \"control\", 0 )\n\tROM_LOAD( {q(KEY)} 0x00, 0x80, {sums(rd(KEY))} ) "
          "// megaman.key with in2 = 0x36\nROM_END")


if __name__ == "__main__":
    main()
