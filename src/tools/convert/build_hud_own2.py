"""The 2-player HUD's own name (1:1) and portrait (widened like the rest of that HUD).

usage: python3 -I build_hud_own2.py --rom <ff2 rom> [--slots <portrait slots table>] <assets dir>
(the BG3 characters from the ROM's bg3_font, $80:A6E7, the portraits from $7F:D800 (boot block $87:F500),
b_hud_rom.py)

FF2 draws a player's name on BG3 row 0 (four words $2800 | tile, the character's name tiles:
Maki $00-$03, Haggar $04-$07, Carlos $08-$0B, palette 2) at column 1 (panel 0) or 18 (panel 1), and
its portrait on rows 1-2 at columns 1-2 / 18-19 (words $6C11 $6C10 / $6C13 $6C12 and $6C15 $6C14 /
$6C17 $6C16: the portrait's four tiles h-flipped, palette 3; FF2 copies the character's portrait,
the graphics at $7F:D800 + id x 64 with id 0 Maki, 1 Haggar, 2 Carlos, into those tiles), the bar
from column 3 / 20. The 2-player HUD widens FF2's 256 pixels to 384 (screen x shows FF2 pixel 2x / 3,
build_hud.py), so per panel and character the screen cells over those columns, as scroll1 cells
(drawn, moved and switched with the rest of the HUD's cells):
  - the name: panel 0 screen columns 1-7 (x 8-63), panel 1 columns 27-32 (x 216-263); pens 1-3 of
    scroll1 palette 2 (FF2's BG3 palette 2). The name's four words are copied 1:1, not widened
    (hud_names.py): the 32-pixel strip at x 12-43 / 216-247, the mapped left edge of FF2's column 1 / 18,
    where the widened portrait below it starts too; the rest of the words' widened span blank.
  - the portrait (24 x 16 widened, FF2's x 8-23 / 144-159): panel 0 columns 1-3 of rows 1-2 (x 8-31:
    the blank column 0's last 4 pixels, the portrait's first 20), panel 1 columns 27-29 (x 216-239);
    pens 1-3 of scroll1 palette 3 (FF2's BG3 palette 3). Panel 1's cells start on a cell, so the
    in-panel PLAYER SELECT draws them at its own cell-aligned columns too.
  - panel 0's column 4 (x 32-39) holds the portrait's last 4 pixels and the bar word's first 4 (FF2
    column 3, an odd column): for each character, row and word tools/convert/hud_enum.c lists at
    column 3 ("col3"), the cell in the combined scroll1 palette of palette 3 and the word's
    (build_hud.py's hud_combo: pens 1-3 the portrait's, 5-7 the word's), or palette 3 when the word
    is blank.
The tiles go into scroll1's extension ranges after the bar start's (HUDBAR0_SC1_END); a tile an
earlier builder's unit there holds is reused. Writes <assets dir>/hudown2_assets.h and gfx.bin.
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
from cps1_board import Sc1Tiles, board  # noqa: E402
from snes_ppu import decode_tile  # noqa: E402
from hud_names import own_name, own_words  # noqa: E402

BOARD = board()
CHR_WORD = 0x4000
NAME_PAL, FACE_PAL = 2, 3
BLANK_WORD = 0x0020


def word_pixels(vram, w):
    rows = decode_tile(vram, CHR_WORD * 2 + (w & 0x3FF) * 16, 2)
    if w & 0x4000:
        rows = [r[::-1] for r in rows]
    if w & 0x8000:
        rows = rows[::-1]
    return rows


def portrait(wram, pid):
    """FF2's portrait id pid (2 x 2 tiles at $7F:D800 + id x 64) h-flipped: 16 rows of 16 colours"""
    src = wram[0x1D800 + pid * 64:0x1D800 + pid * 64 + 64]
    t4 = [decode_tile(src, k * 16, 2) for k in range(4)]
    img = [[0] * 16 for _ in range(16)]
    for n, t in enumerate(t4):
        for y in range(8):
            for x in range(8):
                img[(n >> 1) * 8 + y][(n & 1) * 8 + x] = t[y][x]
    return [r[::-1] for r in img]


class Row:
    """one FF2 BG3 row's pixels by column: (colour 0-3, which source 0 / 1) from words or a portrait"""
    def __init__(self, vram):
        self.vram, self.src, self.names = vram, {}, []

    def name(self, panel, ch):
        """character ch's own name in panel 0 / 1: its words, and over their widened span the name 1:1
        (hud_names.own_name)"""
        col0 = (1, 18)[panel]
        for k, w in enumerate(own_words(ch)):
            self.word(col0 + k, w)
        self.names.append(own_name(self.vram, ch, panel))

    def word(self, col, w, tag=1):
        self.src[col] = ("w", w, tag)

    def face(self, col0, img, y0, tag=0):
        for k in range(2):
            self.src[col0 + k] = ("f", (img, y0, 8 * k), tag)

    def px(self, p, y):
        kind, v, tag = self.src.get(p // 8, ("w", BLANK_WORD, 1))
        if kind == "w":
            return word_pixels(self.vram, v)[y][p % 8], tag
        img, y0, x0 = v
        return img[y0 + y][x0 + p % 8], tag

    def cell(self, c, pens):
        """screen column c widened (x shows FF2 pixel 2x / 3); pens(colour, tag) -> pen, 15 for colour 0"""
        out = []
        for y in range(8):
            row = []
            for x in range(8 * c, 8 * c + 8):
                n = next((f for f, (lo, hi) in self.names if lo <= x < hi), None)
                if n:
                    p = n.px(x, y)
                    v, tag = (p[0] if p else 0), 1
                else:
                    v, tag = self.px((2 * x) // 3, y)
                row.append(15 if v == 0 else pens(v, tag))
            out.append(tuple(row))
        return tuple(out)


def main():
    # the BG3 characters and the portraits from ff2.sfc (bg3_font, $7F:D800, b_hud_rom.py)
    import b_hud_rom
    rom_path, slots, rest = b_hud_rom.rom_args(sys.argv[1:])
    out = rest[0]
    rom = b_hud_rom.fi.load_rom(rom_path)
    vram = b_hud_rom.hud_vram(rom, b_hud_rom.load_slots(slots) if slots else None)
    wram = b_hud_rom.boot_wram(rom)
    tool = os.path.join(ROOT, "out", "harness", "hud_enum")
    os.makedirs(os.path.dirname(tool), exist_ok=True)
    subprocess.run(["gcc", "-std=c99", "-O2", "-o", tool, os.path.join(HERE, "hud_enum.c"),
                    os.path.join(ROOT, "game", "engine", "hud.c")], check=True)
    res = subprocess.run([tool, rom_path, os.path.join(out, "hud_template.txt")], check=True,
                         capture_output=True, text=True)
    col3 = sorted({int(l.split()[1], 16) for l in res.stdout.splitlines() if l.startswith("col3 ")})
    if not col3:
        raise SystemExit("hud_enum listed no column 3 words")
    combo = [int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]+", open(os.path.join(out, "hud_assets.c")).read()
                                             .split("hud_combo[24] = {")[1].split("}")[0])]
    first = int(re.search(r"HUDBAR0_SC1_END (0x[0-9a-fA-F]+)",
                          open(os.path.join(out, "hudbar0_assets.h")).read()).group(1), 16)
    gfx_path = os.path.join(out, "gfx.bin")
    gfx = BOARD.load_gfx(gfx_path)
    tiles = Sc1Tiles(BOARD, gfx, first)
    same = lambda v, tag: v                                        # noqa: E731
    names, faces0, faces1, col4 = [], [], [], []
    for s, (f0, c0, c1) in enumerate(((1, 1, 7), (18, 27, 32))):
        per = []
        for ch in range(3):
            r = Row(vram)
            r.name(s, ch)
            per.append([tiles.put(r.cell(c, same), c) for c in range(c0, c1 + 1)])
        names.append(per)
    for ch in range(3):
        img = portrait(wram, ch)
        f0r, f1r = [], []
        for half in range(2):
            r = Row(vram)
            r.face(1, img, 8 * half)
            r.face(18, img, 8 * half)
            f0r.append([tiles.put(r.cell(c, same), c) for c in (1, 2, 3)])
            f1r.append([tiles.put(r.cell(c, same), c) for c in (27, 28, 29)])
            for w in col3:
                r.word(3, w)
                pal_w = (w >> 10) & 7
                cell = r.cell(4, lambda v, tag: v if tag == 0 else 4 + v)
                if all(p == 15 or p < 4 for row in cell for p in row):
                    pal = FACE_PAL
                else:
                    key = FACE_PAL | (pal_w << 4)
                    if key not in combo:
                        raise SystemExit(f"no combined palette for portrait palette 3 and word {w:04x}")
                    pal = 8 + combo.index(key)
                col4.append((((ch * 2 + half) << 16) | w, tiles.put(cell, 4), pal))
        faces0.append(f0r)
        faces1.append(f1r)
    nxt = tiles.write()
    open(gfx_path, "wb").write(gfx)
    col4.sort()
    arr = lambda v: "{" + ", ".join(f"0x{x:04x}" for x in v) + "}"  # noqa: E731
    with open(os.path.join(out, "hudown2_assets.h"), "w") as f:
        f.write("/* generated by tools/convert/build_hud_own2.py */\n#ifndef HUDOWN2_ASSETS_H\n#define HUDOWN2_ASSETS_H\n"
                f"#define HUDOWN2_SC1_FIRST 0x{first:04x}\n#define HUDOWN2_SC1_END 0x{nxt:04x}\n"
                f"#define HUDOWN2_NAME_PAL {NAME_PAL}\n#define HUDOWN2_FACE_PAL {FACE_PAL}\n"
                f"#define HUDOWN2_COL4 {len(col4)}\n"
                "/* per panel and character (0 Maki, 1 Haggar, 2 Carlos): the name's scroll1 codes, panel 0 screen\n"
                " * columns 1-7, panel 1 columns 27-32 (row 0) */\n"
                "static const unsigned short hudown2_name[2][3][7] = {\n")
        for s in range(2):
            f.write("  {" + ", ".join(arr((names[s][c] + [0x4bff] * 7)[:7]) for c in range(3)) + "},\n")
        f.write("};\n/* per character and HUD row 1 / 2: the portrait's codes, panel 0 screen columns 1-3, panel 1 (and a\n"
                " * cell-aligned PLAYER SELECT) columns 27-29, palette HUDOWN2_FACE_PAL */\n"
                "static const unsigned short hudown2_face[2][3][2][3] = {\n")
        for fs in (faces0, faces1):
            f.write("  {" + ", ".join("{" + ", ".join(arr(fs[c][h]) for h in range(2)) + "}" for c in range(3)) + "},\n")
        f.write("};\n/* panel 0's screen column 4: sorted by (character x 2 + row - 1) << 16 | FF2 column 3's word ->\n"
                " * the cell's code and scroll1 palette */\n"
                "static const unsigned long hudown2_c4key[HUDOWN2_COL4] = {\n")
        for i in range(0, len(col4), 6):
            f.write("  " + " ".join(f"0x{k:08x}UL," for k, _, _ in col4[i:i + 6]) + "\n")
        f.write("};\nstatic const unsigned short hudown2_c4val[HUDOWN2_COL4][2] = {\n")
        for i in range(0, len(col4), 8):
            f.write("  " + " ".join(f"{{0x{c:04x}, {p}}}," for _, c, p in col4[i:i + 8]) + "\n")
        f.write("};\n#endif\n")
    print(f"own name and portrait: {len(col4)} column 4 cells ({len(col3)} words), {tiles.count()} new scroll1 tiles "
          f"(0x{first:04x}-0x{nxt - 1:04x})")


if __name__ == "__main__":
    main()
