"""The test / service menu's art (milestone 6, docs/m6_test_menu.md: Mega Man: The Power Battle's
menu, drawn in FF2's 8 x 8 ASCII font): scroll1 tiles and palettes.

usage: python3 -I build_test_menu.py --rom <ff2.sfc> <d_title table> <assets dir>

  --rom                the title's steady frame from the ROM (tools/rombuild/d_screens.py and its table
                       tools/rombuild/recorded/d_title.tsv): FF2's 8 x 8 ASCII font (BG3, chr $4000,
                       ff2_image.bg3_font), as build_scores.py reads it
  <assets dir>         after build_hud_faces.py (HUDFACE_SC1_END: the first free scroll1 code);
                       megaman only (the extension ranges; a one-bank board gets no test menu)

Scroll1 tiles (8 x 8, pen 15 transparent):
  - TM_CHARS: FF2's glyphs with the pen by glyph row (the letter's pixels in row y take pen
    y + 1, 1-7; FF2's edge pen 8), so each palette is a colour ramp down the letters as the
    reference's text; '_' (FF2's $5F is a symbol) is ours, a line in FF2's style;
  - 15 solid tiles, pens 0-14 (the colour bars: level k + 1 in pen k);
  - the crosshatch's 16 x 16 cell as 4 tiles (top left, top right, bottom left, bottom right, pen 1);
  - a DIP switch's 16 x 16 picture as 4 tiles a switch number and position (ours: body pen 1,
    slot 2, slider 3 Off / 6 On, number 4, the bank's lower edge 5).
Palettes (CPS-1 words, brightness F): TM_PAL_* below.

Writes the tiles into <assets dir>/gfx.bin and test_assets.h / test_assets.c.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mock_title as mt  # noqa: E402
from cps1_board import Sc1Tiles, board  # noqa: E402
from cps1_gfx import cps_colour  # noqa: E402

BOARD = board()
TM_CHARS = " !&()+-./0123456789:<=>?ABCDEFGHIJKLMNOPQRSTUVWXYZ_abcdefghijklmnopqrstuvwxyz"
UNDERSCORE = [[0] * 8 for _ in range(6)] + [[1] * 7 + [0], [0] + [3] * 7]
# 3 x 5 switch numbers (ours)
DIGITS = {1: (2, 6, 2, 2, 7), 2: (6, 1, 2, 4, 7), 3: (6, 1, 2, 1, 6), 4: (5, 5, 7, 1, 1), 5: (7, 4, 6, 1, 6),
          6: (3, 4, 6, 5, 2), 7: (7, 1, 2, 2, 2), 8: (2, 5, 2, 5, 2)}


def ramp(rows, edge):
    return [(0, 0, 0)] + rows + [edge] + [(0, 0, 0)] * 7


# letter colours by glyph row (pens 1-7) and the edge (pen 8), from Mega Man's test mode (MAME snapshots,
# out/m6_test/megaman_ref): the text, the values, the lit inputs and warnings
PALS = [
    ("TEXT", ramp([(255, 255, 204), (255, 255, 153), (255, 238, 102), (255, 204, 85), (255, 153, 34), (255, 119, 51),
                   (255, 85, 68)], (0, 51, 102))),
    ("VALUE", ramp([(255, 255, 255), (204, 255, 255), (153, 238, 255), (85, 204, 255), (68, 153, 255), (34, 119, 255),
                    (0, 102, 238)], (119, 119, 119))),
    ("PINK", ramp([(255, 238, 255), (255, 204, 238), (255, 170, 204), (255, 136, 187), (255, 102, 170), (255, 68, 153),
                   (255, 68, 153)], (0, 51, 153))),
    ("RED", [(k * 17, 0, 0) for k in range(1, 16)] + [(0, 0, 0)]),
    ("GREEN", [(0, k * 17, 0) for k in range(1, 16)] + [(0, 0, 0)]),
    ("BLUE", [(0, 0, k * 17) for k in range(1, 16)] + [(0, 0, 0)]),
    ("WHITE", [(k * 17, k * 17, k * 17) for k in range(1, 16)] + [(0, 0, 0)]),
    ("HATCH", [(0, 0, 0), (170, 221, 238)] + [(0, 0, 0)] * 14),
    ("HATCH_RED", [(0, 0, 0), (255, 0, 0)] + [(0, 0, 0)] * 14),
    ("DIP", [(0, 0, 0), (221, 221, 221), (34, 34, 51), (17, 255, 68), (17, 17, 34), (119, 119, 119), (51, 153, 255)]
     + [(0, 0, 0)] * 9),
    ("DIP_HI", [(0, 0, 0), (238, 102, 187), (34, 34, 51), (17, 255, 68), (17, 17, 34), (119, 119, 119), (51, 153, 255)]
     + [(0, 0, 0)] * 9),
]


def glyph(font, ch):
    g = UNDERSCORE if ch == "_" else font.pens(ch)
    return tuple(tuple(15 if p == 0 else (min(y, 6) + 1 if p == 1 else 8) for p in row) for y, row in enumerate(g))


def split(pix16):
    """16 x 16 pens -> top left, top right, bottom left, bottom right 8 x 8 tiles"""
    return [tuple(tuple(pix16[y0 + y][x0:x0 + 8]) for y in range(8)) for y0, x0 in ((0, 0), (0, 8), (8, 0), (8, 8))]


def hatch_cell():
    return [[1 if cx in (0, 15) or cy in (0, 15) or (cy == 8 and cx in (7, 8)) else 15 for cx in range(16)]
            for cy in range(16)]


def switch(n, on):
    p = [[1] * 16 for _ in range(15)] + [[5] * 16]
    for y in range(2, 14):
        for x in range(6, 14):
            p[y][x] = 2
    for y in range(8, 13) if on else range(3, 8):
        for x in range(7, 13):
            p[y][x] = 6 if on else 3
    for gy, bits in enumerate(DIGITS[n]):
        for gx in range(3):
            if bits >> (2 - gx) & 1:
                p[9 + gy][1 + gx] = 4
    return p


def title_source(args):
    """(the title's steady frame from the ROM, the rest of the arguments)"""
    if not args or args[0] != "--rom":
        raise SystemExit(__doc__)
    sys.path.insert(0, os.path.join(HERE, "..", "rombuild"))
    import d_screens as ds
    import ff2_image as fi
    return ds.Source(fi.load_rom(args[1]), ds.Table(args[2]), "logo"), args[3:]


def main():
    cap, rest = title_source(sys.argv[1:])
    out, = rest
    if not BOARD.sc1_ext():
        print("one-bank board: no test menu art")
        return
    h = open(os.path.join(out, "hudface_assets.h")).read()
    first = int(re.search(r"HUDFACE_SC1_END 0x([0-9a-f]+)", h).group(1), 16)
    gfx_path = os.path.join(out, "gfx.bin")
    gfx = BOARD.load_gfx(gfx_path)
    (_, _, _), vram, cgram = mt.layers(cap, mt.STEADY)
    font = mt.Font(vram, 0x4000, cgram, 2, False)
    t = Sc1Tiles(BOARD, gfx, first)
    chars = [t.put(glyph(font, ch), 0) if ch != " " else BOARD.last("sc1") for ch in TM_CHARS]
    solid = [t.put(tuple(tuple([k] * 8) for _ in range(8)), 0) for k in range(15)]
    hatch = [t.put(q, 0) for q in split(hatch_cell())]
    dip = []                                   # [switch 1-8][off, on][4 quarters]
    for n in range(1, 9):
        dip.append([[t.put(q, 0) for q in split(switch(n, on))] for on in (0, 1)])
    end = t.write()
    open(gfx_path, "wb").write(gfx)
    char_code = [BOARD.last("sc1")] * 96      # 0x20-0x7F; a character the font lacks: blank
    for ch, c in zip(TM_CHARS, chars):
        char_code[ord(ch) - 0x20] = c
    pal_words = [[cps_colour(c) if i != 15 else 0 for i, c in enumerate(p)] for _, p in PALS]

    def arr(v):
        return ", ".join(f"0x{x:04x}" for x in v)
    hd = ["/* Generated by tools/convert/build_test_menu.py from your own FF2 captures. */",
          "#ifndef TEST_ASSETS_H", "#define TEST_ASSETS_H", "#define TEST_MENU_ASSETS 1",
          "extern const unsigned short tm_char_code[96];   /* scroll1 code of ASCII 0x20 + i (the blank code when none) */",
          "extern const unsigned short tm_solid_code[15];  /* a solid tile of pen k */",
          "extern const unsigned short tm_hatch_code[4];   /* the crosshatch cell: top left, top right, bottom left, bottom right */",
          "extern const unsigned short tm_dip_code[8][2][4];   /* switch n + 1, Off / On, the same quarters */"]
    for i, (n, _) in enumerate(PALS):
        hd.append(f"#define TM_PAL_{n} {i}")
    hd += [f"#define TM_PALS {len(PALS)}", "extern const unsigned short tm_pal[TM_PALS][16];",
           f"#define TM_SC1_FIRST 0x{first:04x}", f"#define TM_SC1_END 0x{end:04x}", "#endif", ""]
    open(os.path.join(out, "test_assets.h"), "w").write("\n".join(hd))
    src = ["/* Generated by tools/convert/build_test_menu.py from your own FF2 captures. */", '#include "test_assets.h"',
           f"const unsigned short tm_char_code[96] = {{ {arr(char_code)} }};",
           f"const unsigned short tm_solid_code[15] = {{ {arr(solid)} }};",
           f"const unsigned short tm_hatch_code[4] = {{ {arr(hatch)} }};",
           "const unsigned short tm_dip_code[8][2][4] = {"
           + ", ".join("{ " + ", ".join("{ " + arr(q) + " }" for q in sw) + " }" for sw in dip) + " };",
           "const unsigned short tm_pal[TM_PALS][16] = {" + ", ".join("{ " + arr(w) + " }" for w in pal_words) + " };", ""]
    open(os.path.join(out, "test_assets.c"), "w").write("\n".join(src))
    print(f"test menu: scroll1 0x{first:04x}-0x{end - 1:04x} ({t.count()} tiles), {len(PALS)} palettes")


if __name__ == "__main__":
    main()
