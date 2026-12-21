"""Check ff2_unpack against Mesen memory dumps (development tool; reads captures, not shipped).

usage: python3 -I verify_dumps.py <ff2.sfc> <out.tsv> <dump>...
A dump is a 128 KB WRAM image (*.wram or wram_*.bin); a sibling *.vram (64 KB) is used when present.
A VRAM dump without work RAM is given as <file.vram>:<area> and checks the graphics packs only.
For the area in the dump ($7E:ADC6) it compares, byte for byte:
  map    unpack($8F:93CF[area]) against $7F:0000
  cells  unpack($93:98D1[area]) against $7E:E000
  vram   32 zero bytes + the area's graphics packs against VRAM byte 0
  boot   unpack($88:BB00) against $7F:8000 and unpack($87:F500) against $7F:C000
FF2 edits maps and cells while an area runs (wall breaks, load-time copies), so a block counts as
proven when at least one dump holds it exactly; the per-dump rows show the rest.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ff2_tables import (AREAS, area_vram_image, cell_src, gfx_list, load_rom, map_src,  # noqa: E402
                        pack_src, unpack)


def diff(a, b):
    n = min(len(a), len(b))
    return sum(1 for i in range(n) if a[i] != b[i]) + (len(a) - n)


def main():
    rom = load_rom(sys.argv[1])
    cache = {}

    def U(a):
        if a not in cache:
            cache[a] = unpack(rom, a)
        return cache[a]

    proven = {}      # (kind, source) -> [exact, total]
    rows = ["dump\tarea\tmap_diff\tmap_len\tcells_diff\tcells_len\tvram_diff\tvram_len\tboot8000_diff\tbootc000_diff"]

    def mark(kind, src, d):
        p = proven.setdefault((kind, src), [0, 0])
        p[1] += 1
        p[0] += d == 0

    def packs(v, area):
        off = 32
        for k in gfx_list(rom, area):     # per pack, so one late VRAM write fails one pack only
            blk = U(pack_src(rom, k))
            mark("gfx", pack_src(rom, k), diff(blk, v[off:off + len(blk)]))
            off += len(blk)

    for path in sys.argv[3:]:
        if ".vram:" in path:
            vp, area = path.rsplit(":", 1)
            g = area_vram_image(rom, int(area))
            v = open(vp, "rb").read()
            packs(v, int(area))
            rows.append("%s\t%s\t-\t-\t-\t-\t%d\t%d\t-\t-" % (vp, area, diff(g, v[:len(g)]), len(g)))
            continue
        w = open(path, "rb").read()
        if len(w) != 0x20000:
            continue
        area = w[0xADC6]
        if area >= AREAS:
            continue
        m, c = U(map_src(rom, area)), U(cell_src(rom, area))
        md = diff(m, w[0x10000:0x10000 + len(m)])
        cd = diff(c, w[0xE000:0xE000 + len(c)])
        mark("map", map_src(rom, area), md)
        if c:
            mark("cells", cell_src(rom, area), cd)
        b8, bc = U(0x88BB00), U(0x87F500)
        d8 = diff(b8, w[0x18000:0x18000 + len(b8)])
        dc = diff(bc, w[0x1C000:0x1C000 + len(bc)])
        mark("boot", 0x88BB00, d8)
        mark("boot", 0x87F500, dc)
        vd = vl = "-"
        vp = path[:-5] + ".vram" if path.endswith(".wram") else None
        if vp and os.path.exists(vp):
            v = open(vp, "rb").read()
            g = area_vram_image(rom, area)
            vl = len(g)
            vd = diff(g, v[:len(g)])
            packs(v, area)
        rows.append("%s\t%d\t%d\t%d\t%d\t%d\t%s\t%s\t%d\t%d" % (path, area, md, len(m), cd, len(c), vd, vl, d8, dc))
    rows.append("")
    rows.append("#kind\tsource\texact_dumps\tdumps")
    for (k, s), (e, t) in sorted(proven.items()):
        rows.append("#%s\t$%02X:%04X\t%d\t%d" % (k, s >> 16, s & 0xFFFF, e, t))
    open(sys.argv[2], "w").write("\n".join(rows) + "\n")
    kinds = {}
    for (k, s), (e, t) in proven.items():
        kk = kinds.setdefault(k, [0, 0])
        kk[1] += 1
        kk[0] += e > 0
    for k, (e, t) in sorted(kinds.items()):
        print("%-6s %d of %d blocks proven exact" % (k, e, t))


if __name__ == "__main__":
    main()
