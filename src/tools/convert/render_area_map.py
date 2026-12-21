"""Render a whole FF2 area's background layers from its decompressed stage map.

usage: python3 -I render_area_map.py --rom <ff2.sfc> <work RAM moment> <video moment> <out dir>
           [--table <moments table>] [--rows0 A-B] [--rows1 C-D] [--chr0 W] [--chr1 W]

The moments are names in tools/rombuild/recorded/a_stage.tsv (or --table); their work RAM, VRAM and
CGRAM are built from the ROM by tools/rombuild/grp_a_stage.py. A page the area's map does not reach
(page + $800 past the map's length) is left out as no page.

An area load ($80:DB6D) decompresses the area's map into bank $7F ($80:A5F7) and
builds the page table at $7E:AB67 ($80:9031): one word per 256x256-pixel region,
32 regions to a row (index = (y >> 8) * 32 + (x >> 8)), the byte offset of a
32x32-word SNES tilemap page in bank $7F, or $FFFF for none. The street layer
(BG1) and the back layer (BG2) use separate rows of the same table; by default
BG1 takes the rows from the camera's ($AB41) to the second layer's ($AB49)
and BG2 the rows from there on. Character bases are word addresses in VRAM
(defaults: 0 for both, as stage 1 sets them).

The work RAM moment must lie inside the area (any frame: the map and the
characters stay loaded for the whole area). Writes bg0_map.png / bg1_map.png
(RGBA, colour 0 transparent), bg0_prio.png / bg1_prio.png (0 empty, 128 low,
255 high priority) and layout.txt (the rows, columns and regions used, in FF2
world pixels).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from PIL import Image  # noqa: E402
from snes_ppu import decode_tile, palette  # noqa: E402


def arg(args, name, default):
    return args[args.index(name) + 1] if name in args else default


def rows_of(spec):
    a, b = spec.split("-")
    return list(range(int(a), int(b) + 1))


def render(wram, vram, pal, pages, rows, chr_word):
    cols = [c for c in range(32) if any(pages[r * 32 + c] != 0xFFFF for r in rows)]
    if not cols:
        return None, None, cols
    w = (max(cols) + 1) * 256
    img = Image.new("RGBA", (w, len(rows) * 256), (0, 0, 0, 0))
    pri = Image.new("L", img.size, 0)
    px, pp = img.load(), pri.load()
    cache = {}
    for ri, r in enumerate(rows):
        for c in cols:
            p = pages[r * 32 + c]
            if p == 0xFFFF:
                continue
            base = 0x10000 + p                      # bank $7F
            for ty in range(32):
                for tx in range(32):
                    a = base + (ty * 32 + tx) * 2
                    e = wram[a] | (wram[a + 1] << 8)
                    t, pn = e & 0x3FF, (e >> 10) & 7
                    prio, hf, vf = (e >> 13) & 1, (e >> 14) & 1, (e >> 15) & 1
                    if t not in cache:
                        cache[t] = decode_tile(vram, (chr_word * 2 + t * 32) & 0xFFFF, 4)
                    tile = cache[t]
                    for y in range(8):
                        row = tile[7 - y if vf else y]
                        for x in range(8):
                            col = row[7 - x if hf else x]
                            if col:
                                X, Y = c * 256 + tx * 8 + x, ri * 256 + ty * 8 + y
                                px[X, Y] = pal[pn * 16 + col] + (255,)
                                pp[X, Y] = 255 if prio else 128
    return img, pri, cols


def rom_moments(rom_path, wram_name, video_name, table=None):
    """(work RAM, VRAM, CGRAM) of recorded moments, built from the ROM (tools/rombuild/grp_a_stage.py), and the
    length of the area's map as $80:A5F7 unpacks it"""
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "rombuild"))
    import ff2_image as fi
    import grp_a_stage as gs
    rom = fi.load_rom(rom_path)
    t = gs.load(table or gs.TABLE)
    return (gs.wram(rom, t[wram_name]), gs.vram(rom, t[video_name]), gs.cgram(rom, t[video_name]),
            len(fi.area_map(rom, t[wram_name]["area"])))


def main():
    args = sys.argv[1:]
    if not args or args[0] != "--rom":
        raise SystemExit(__doc__)
    wram, vram, cg, map_len = rom_moments(args[1], args[2], args[3], arg(args, "--table", None))
    args = args[4:]
    pal = palette(cg)
    out = args[0]
    os.makedirs(out, exist_ok=True)
    pages = [wram[0xAB67 + 2 * i] | (wram[0xAB68 + 2 * i] << 8) for i in range(256)]
    # a page the map does not reach holds no map words (area 6's $1800: the graphics' bytes $80:A56F left)
    pages = [p if p == 0xFFFF or p + 0x800 <= map_len else 0xFFFF for p in pages]
    r0 = (wram[0xAB42]) & 0x1F                      # camera y >> 8
    r1 = (wram[0xAB4A]) & 0x1F                      # second layer y >> 8
    used = [r for r in range(8) if any(pages[r * 32 + c] != 0xFFFF for c in range(32))]
    rows0 = rows_of(arg(args, "--rows0", f"{r0}-{max(r0, r1 - 1)}"))
    rows1 = rows_of(arg(args, "--rows1", f"{r1}-{max([r for r in used if r >= r1] or [r1])}"))
    lines = [f"page rows in use: {used}; camera row {r0}, second layer row {r1}"]
    for layer, rows, chr_word in ((0, rows0, int(arg(args, "--chr0", "0"), 0)),
                                  (1, rows1, int(arg(args, "--chr1", "0"), 0))):
        img, pri, cols = render(wram, vram, pal, pages, rows, chr_word)
        if img is None:
            lines.append(f"bg{layer}: rows {rows}: no pages")
            continue
        img.save(os.path.join(out, f"bg{layer}_map.png"))
        pri.save(os.path.join(out, f"bg{layer}_prio.png"))
        regions = [(r, c) for r in rows for c in cols if pages[r * 32 + c] != 0xFFFF]
        lines.append(f"bg{layer}: rows {rows} columns {cols[0]}-{cols[-1]}, image {img.width}x{img.height} "
                     f"(FF2 world y {rows[0] * 256}), regions {regions}")
    open(os.path.join(out, "layout.txt"), "w").write("\n".join(lines) + "\n")
    print("\n".join(lines))


if __name__ == "__main__":
    main()
