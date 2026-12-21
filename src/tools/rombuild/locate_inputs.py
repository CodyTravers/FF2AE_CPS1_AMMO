"""Find where a capture's palettes and tiles live in the ROM (development tool, not shipped).

usage: python3 -I locate_inputs.py <ff2.sfc> <out.tsv> <dump>...
Dumps: *.cgram (512 bytes: 16 palettes of 32 bytes) and *.vram (64 KB: 2048 tiles of 32 bytes).
Each 32-byte unit that is not uniform is looked up in
  rom:<addr>       the raw ROM at any even offset (FF2's palettes $83:F560 + 32 id; sprite tiles)
  blk:<src>+<off>  an unpacked block at an even offset (graphics packs, maps, cells, the boot
                   blocks $88:BB00 -> $7F:8000 and $87:F500 -> $7F:C000, $88:9800, $88:B500)
Per dump the rows give the found / not-found counts and the first location of each found unit.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ff2_tables import (AREAS, FIXED, cell_src, gfx_list, load_rom, map_src, pack_src,  # noqa: E402
                        unpack)


def main():
    rom = load_rom(sys.argv[1])
    idx = {}
    for o in range(0, len(rom) - 32, 2):
        k = rom[o:o + 32]
        if k not in idx:
            bank = 0x80 + o // 0x8000
            idx[k] = "rom:$%02X:%04X" % (bank, 0x8000 + o % 0x8000)
    srcs = set(s for _, s, _, _ in FIXED)
    for a in range(AREAS):
        srcs.add(map_src(rom, a))
        srcs.add(cell_src(rom, a))
        for k in gfx_list(rom, a):
            srcs.add(pack_src(rom, k))
    for s in sorted(srcs):
        b = unpack(rom, s)
        for o in range(0, len(b) - 31, 2):
            k = b[o:o + 32]
            if k not in idx:
                idx[k] = "blk:$%02X:%04X+%04X" % (s >> 16, s & 0xFFFF, o)
    rows = ["dump\tunits\tfound_rom\tfound_block\tnot_found\tnot_found_units"]
    for path in sys.argv[3:]:
        d = open(path, "rb").read()
        fr = fb = 0
        miss = []
        units = 0
        for u in range(0, len(d), 32):
            k = d[u:u + 32]
            if len(k) < 32 or k.count(k[0]) == 32 or k == k[:2] * 16:
                continue
            units += 1
            loc = idx.get(k)
            if loc is None:
                miss.append(u // 32)
            elif loc.startswith("rom"):
                fr += 1
            else:
                fb += 1
        rows.append("%s\t%d\t%d\t%d\t%d\t%s" % (path, units, fr, fb, len(miss), ",".join("%x" % m for m in miss[:64])))
        print("%-60s %5d units: %5d rom, %5d block, %5d not found" % (path[-60:], units, fr, fb, len(miss)))
    open(sys.argv[2], "w").write("\n".join(rows) + "\n")


if __name__ == "__main__":
    main()
