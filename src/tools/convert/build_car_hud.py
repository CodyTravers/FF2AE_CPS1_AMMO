"""The bonus stages' big digits at player 1's place in the 2-player HUD ($82:D060), widened.

usage: python3 -I build_car_hud.py --rom <ff2 rom> <assets dir>
(the BG3 characters from the ROM's bg3_font, $80:A6E7, b_hud_rom.py; the digits $C0-$F3, the lives
digits and the blank word are all in it)

FF2 draws player 1's tally as five big digits at BG3 columns 3-12 of HUD rows 2-3 ($82:F907's
offset): an odd column, so each widened pair of FF2 columns (2k, 2k + 1; three scroll1 cells, screen
column X showing FF2 pixel 2X / 3, as build_hud.py) holds the right half of one digit and the left
half of the next. The HUD's pair tiles (build_hud.py) only hold pairs at even columns. This builder
makes, for both rows (the digits' top words $24C0 + 2 n and the bottom ones + $10; n from $82:E967),
the scroll1 tiles of those cells:
  - right[r][d]: the third cell of a pair whose second word is digit d's left word (FF2 column 3 + 2i);
  - left[r][d]: the first cell of a pair whose first word is digit d's right word (column 4 + 2i);
  - mid[r][a][b]: the middle cell of the pair (right word of digit a, left word of digit b);
  - end[r][d]: the middle cell of (right word of digit d, the blank word $0020 at column 13);
  - start[r][k][d]: the middle cell of (column 2's word, left word of digit d). Row 2's column 2 is the
    portrait's (a sprite: its cells transparent here), k 0. Row 3's is the lives digit ($2830 + k,
    BG3 palette 2, k 0-9; k 10 blank): its pixels take pens 5-7, which the runtime gives palette 2's
    colours in scroll1 palette 6 (the digits' palette, pens 1-3) while the digits show.
Pen 15 is transparent (FF2 colour 0). The tiles go into scroll1's extension ranges after the ending's
font (ENDING_SC1_END of ending_assets.h); a tile an earlier builder's unit there holds is reused.
Writes <assets dir>/carhud_assets.h / .c and the tiles into gfx.bin.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from cps1_board import Sc1Tiles, board  # noqa: E402
from snes_ppu import decode_tile  # noqa: E402

BOARD = board()
CHR_WORD = 0x4000
DIGIT_TABLE = 0x82E967   # digit -> half its first tile ($82:D060)
LIVES0 = 0x2830          # the lives digit's words (row 3, column 2)


def lorom(rom, addr):
    bank, off = (addr >> 16) & 0x7F, addr & 0xFFFF
    return rom[bank * 0x8000 + (off - 0x8000)]


def word_pixels(vram, w):
    rows = decode_tile(vram, CHR_WORD * 2 + (w & 0x3FF) * 16, 2)
    if w & 0x4000:
        rows = [r[::-1] for r in rows]
    if w & 0x8000:
        rows = rows[::-1]
    return rows


def widened(left_rows, right_rows, part):
    """columns 8 * part .. + 7 of the 24-pixel widening of two 8-pixel tiles: (which tile, colour)"""
    src = [[(0, c) for c in left_rows[y]] + [(1, c) for c in right_rows[y]] for y in range(8)]
    return [[src[y][(2 * X) // 3] for X in range(8 * part, 8 * part + 8)] for y in range(8)]


def pens(cells, shift_left=0):
    """(which, colour) -> pens: colour 0 transparent (15); the left tile's colours + shift_left"""
    return tuple(tuple(15 if c == 0 else (c + shift_left if w == 0 else c) for w, c in r) for r in cells)


def main():
    # the digits' BG3 characters from ff2.sfc (bg3_font, b_hud_rom.py)
    import b_hud_rom
    rom_path, _, rest = b_hud_rom.rom_args(sys.argv[1:])
    out = rest[0]
    rom = open(rom_path, "rb").read()
    vram = b_hud_rom.hud_vram(b_hud_rom.fi.load_rom(rom_path))
    hdr = open(os.path.join(out, "ending_assets.h")).read()
    first = int(re.search(r"ENDING_SC1_END (0x[0-9a-fA-F]+)", hdr).group(1), 16)
    gfx_path = os.path.join(out, "gfx.bin")
    gfx = BOARD.load_gfx(gfx_path)
    tiles = Sc1Tiles(BOARD, gfx, first)
    blank = [[0] * 8 for _ in range(8)]
    left = [[0] * 10 for _ in range(2)]
    right = [[0] * 10 for _ in range(2)]
    mid = [[[0] * 10 for _ in range(10)] for _ in range(2)]
    end = [[0] * 10 for _ in range(2)]
    start = [[[0] * 10 for _ in range(11)] for _ in range(2)]
    for r in range(2):
        tl = [word_pixels(vram, (lorom(rom, DIGIT_TABLE + d) << 1) + 0x10 * r) for d in range(10)]
        tr = [word_pixels(vram, (lorom(rom, DIGIT_TABLE + d) << 1) + 0x10 * r + 1) for d in range(10)]
        for d in range(10):
            right[r][d] = tiles.put(pens(widened(blank, tl[d], 2)), 0)
            left[r][d] = tiles.put(pens(widened(tr[d], blank, 0)), 0)
            end[r][d] = tiles.put(pens(widened(tr[d], word_pixels(vram, 0x0020), 1)), 0)
            for b in range(10):
                mid[r][d][b] = tiles.put(pens(widened(tr[d], tl[b], 1)), 0)
            for k in range(11):
                if r == 0 or k == 10:
                    c2 = blank
                else:
                    c2 = word_pixels(vram, LIVES0 + k)
                start[r][k][d] = tiles.put(pens(widened(c2, tl[d], 1), 4), 0)
    nxt = tiles.write()
    open(gfx_path, "wb").write(gfx)

    def arr(name, dims, vals):
        lines = [f"const unsigned short {name}{dims} = {{"]
        for i in range(0, len(vals), 10):
            lines.append("  " + ", ".join(f"0x{v:04x}" for v in vals[i:i + 10]) + ",")
        return "\n".join(lines + ["};"])
    flat = lambda a: [v for x in a for v in (flat(x) if isinstance(x, list) else [x])]  # noqa: E731
    with open(os.path.join(out, "carhud_assets.h"), "w") as f:
        f.write("/* generated by tools/convert/build_car_hud.py */\n#ifndef CARHUD_ASSETS_H\n#define CARHUD_ASSETS_H\n"
                f"#define CARHUD_SC1_FIRST 0x{first:04x}\n#define CARHUD_SC1_END 0x{nxt:04x}\n"
                "#define CARHUD_LIVES0 0x2830   /* row 3 column 2: the lives digit's words (BG3 palette 2) */\n"
                "/* [row][digit]; mid [row][left digit][right digit]; start [row][column 2: 0-9 lives digit, 10 blank][digit] */\n"
                "extern const unsigned short carhud_left[2][10], carhud_right[2][10], carhud_end[2][10];\n"
                "extern const unsigned short carhud_mid[2][10][10], carhud_start[2][11][10];\n#endif\n")
    with open(os.path.join(out, "carhud_assets.c"), "w") as f:
        f.write('#include "carhud_assets.h"\n' + arr("carhud_left", "[2][10]", flat(left)) + "\n"
                + arr("carhud_right", "[2][10]", flat(right)) + "\n" + arr("carhud_end", "[2][10]", flat(end)) + "\n"
                + arr("carhud_mid", "[2][10][10]", flat(mid)) + "\n" + arr("carhud_start", "[2][11][10]", flat(start)) + "\n")
    print(f"car HUD: {tiles.count()} new scroll1 tiles (0x{first:04x}-0x{nxt - 1:04x})")


if __name__ == "__main__":
    main()
