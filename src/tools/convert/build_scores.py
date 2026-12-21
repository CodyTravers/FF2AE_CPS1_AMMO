"""The score table's and the initials entry's art for the CPS-1 sandbox (the chosen designs:
table C with each row's HUD portrait at its end, entry A; tools/convert/mock_scores.py).

usage: python3 -I build_scores.py --rom <ff2.sfc> <d_title table> <assets dir>

  --rom                 from the ROM (tools/rombuild/d_screens.py): the title's steady frame by its table
                        (tools/rombuild/recorded/d_title.tsv: FF2's 8 x 8 ASCII font, BG3 chr $4000, and the
                        title's colours: fire, blue, the metal 2), the stage-name font ff2_image.card_picture,
                        the HUD portraits (BG3 $10-$13) ff2_image.portrait by the characters' name records,
                        the HUD palettes
  <assets dir>          after build_intro.py (its INTRO_SPR_END / INTRO_SC2_END) and
                        build_palettes3.py (player_pal.c: the colour sets)

Sprites (16 x 16, the glyph at the top left, pen 15 transparent):
  - the stage-name font's glyphs SCORES_TALL_CHARS (8 x 16; rows 0-7 pens 1-3, rows 8-15 pens
    4-6, so one palette colours the halves apart, as FF2's title text);
  - the ASCII font's glyphs SCORES_SMALL_CHARS (8 x 8, pens 1-3);
  - the three HUD portraits (16 x 16, pens 1-3) and the portrait's frame (20 x 20 outline,
    pen 4, as 2 x 2 sprites from (-2, -2));
  - the entry cursor (an 8-pixel line, pen 3).
Scroll2 tiles (16 x 16, pen 4 lines): a row's frame, 20 tiles wide and 2 high.
Palettes (CPS-1 words): the sprite palettes SP_* below and, per character and colour set, the
set's colour (scheme b: a row's rank, initials and name solid in its set's colour
with the menu font's navy edge, its frames in the same colour; PLAYER n in the players' colours).

Writes the tiles into <assets dir>/gfx.bin and scores_assets.h / scores_assets.c.
"""
import colorsys
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mock_title as mt  # noqa: E402
from cps1_board import board  # noqa: E402
from cps1_gfx import cps_colour, encode_16  # noqa: E402
from snes_ppu import decode_tile, palette  # noqa: E402

BOARD = board()
TALL = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ."
SMALL = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ./"
# sprite palettes the screens load (the HUD portraits' 30-31 and the players' 27-29 kept)
SP = ["TALL_FIRE", "TALL_COOL", "MENU", "FIRE", "STEEL", "FACE", "P1", "P2", "P3"]


def tile16(pix):
    return encode_16([[15 if c == 0 else c for c in row] for row in pix])


def main():
    args = sys.argv[1:]
    if len(args) != 4 or args[0] != "--rom":
        raise SystemExit(__doc__)
    sys.path.insert(0, os.path.join(HERE, "..", "rombuild"))
    import d_screens as ds
    import ff2_image as fi
    rom = fi.load_rom(args[1])
    cap = ds.Source(rom, ds.Table(args[2]), "logo")
    out = args[3]
    h = open(os.path.join(out, "intro_assets.h")).read()
    spr = int(re.search(r"INTRO_SPR_END 0x([0-9a-f]+)", h).group(1), 16)
    sc2 = int(re.search(r"INTRO_SC2_END 0x([0-9a-f]+)", h).group(1), 16)
    gfx_path = os.path.join(out, "gfx.bin")
    gfx = BOARD.load_gfx(gfx_path)
    spr0, sc20 = spr, sc2

    (bg1, bg2, _), vram, cgram = mt.layers(cap, mt.STEADY)
    cardv = ds.card_font_vram(rom)

    def lum(c):
        return 0.3 * c[0] + 0.59 * c[1] + 0.11 * c[2]
    pix1 = [c[:3] for c in mt.widen(bg1).getdata() if c[3]]
    fire = sorted({c for c in pix1 if c[0] > 150 and c[0] > c[2] + 60}, key=lambda c: -lum(c))
    fire_hi, fire_mid, fire_lo = fire[len(fire) // 6], fire[len(fire) // 2], fire[(5 * len(fire)) // 6]
    blue = min({c for c in pix1 if c[2] > 120 and c[2] > c[0] + 60}, key=lum)
    steel = sorted({c[:3] for c in mt.widen(bg2).getdata() if c[3]}, key=lum)
    st_dark, st_top = steel[1], steel[-1]
    menu = [mt.q4(c) for c in palette(cgram)[8:12]]
    pp = open(os.path.join(out, "player_pal.c")).read().split("player_hair_pal")[0]
    nums = [int(x, 16) for x in re.findall(r"0x([0-9a-f]{4})", pp)]
    set_col = {}
    for c in range(3):
        for v in range(3):
            words = nums[(c * 3 + v) * 16:(c * 3 + v) * 16 + 16]
            cols = [((w >> 8 & 15) * 17, (w >> 4 & 15) * 17, (w & 15) * 17) for w in words[:15]]
            best = max(cols[4:14], key=lambda q: colorsys.rgb_to_hsv(*[x / 255 for x in q])[1] * (sum(q) + 1))
            if c == 2 and v == 2:                       # Carlos's third set: white (build_palettes3.THIRD)
                best = max(cols[8:14], key=sum)
            set_col[c, v] = best
    player_col = [(0xFF, 0xDD, 0x22), (0x66, 0xBB, 0xFF), (0x77, 0xEE, 0x77)]

    def pal(pens):
        w = [cps_colour((0, 0, 0))] * 16
        for i, c in pens.items():
            w[i] = cps_colour(mt.q4(c))
        return w

    navy = menu[3]                                                   # the menu font's edge (pen 1 is the letter)

    def three(c):
        return {1: c, 2: navy, 3: navy}
    pals = {
        "TALL_FIRE": pal({1: blue, 2: fire_lo, 3: fire_hi, 4: blue, 5: fire_lo, 6: fire_mid}),
        "TALL_COOL": pal({1: blue, 2: st_dark, 3: st_top, 4: blue, 5: st_dark, 6: st_top}),
        "MENU": pal({1: menu[1], 2: menu[2], 3: menu[3]}),
        "FIRE": pal({1: (0, 0, 0), 2: fire_lo, 3: fire_hi}),
        "STEEL": pal({1: st_dark, 2: st_dark, 3: st_top}),
        "P1": pal(three(player_col[0])), "P2": pal(three(player_col[1])), "P3": pal(three(player_col[2])),
    }

    def put(pix):
        nonlocal spr
        if spr > BOARD.last("spr"):
            raise SystemExit("sprite range full")
        BOARD.put(gfx, "spr", spr, tile16(pix))
        spr += 1
        return spr - 1

    empty = [[0] * 16 for _ in range(16)]
    tall_code = []
    for ch in TALL:
        t = [decode_tile(cardv, (0x4000 * 2 + (ord(ch) + o) * 16) & 0xFFFF, 2) for o in (0x60, 0xA0)]
        pix = [r[:] for r in empty]
        for y in range(16):
            for x in range(8):
                c = (t[0] if y < 8 else t[1])[y & 7][x]
                if c:
                    pix[y][x] = c + (0 if y < 8 else 3)
        tall_code.append(put(pix))
    small_code = []
    for ch in SMALL:
        g = decode_tile(vram, (0x4000 * 2 + ord(ch) * 16) & 0xFFFF, 2)
        pix = [r[:] for r in empty]
        for y in range(8):
            for x in range(8):
                pix[y][x] = g[y][x]
        small_code.append(put(pix))
    face_code, face_pal = [], None
    for c in range(3):                                                # characters 0 Maki, 1 Haggar, 2 Carlos
        v, cg = ds.hud_portrait_vram(rom, c)
        pix = [r[:] for r in empty]
        for (r, cc), t in {(0, 0): 0x11, (0, 1): 0x10, (1, 0): 0x13, (1, 1): 0x12}.items():
            px = decode_tile(v, (0x4000 * 2 + t * 16) & 0xFFFF, 2)
            for y in range(8):
                for x in range(8):
                    pix[r * 8 + y][cc * 8 + x] = px[y][7 - x]          # the HUD's words are h-flipped
        face_code.append(put(pix))
        fp = palette(cg)[12:16]                                       # BG3 palette 3 (the portraits')
        face_pal = pal({1: fp[1], 2: fp[2], 3: fp[3]})
    pals["FACE"] = face_pal
    box = [[0] * 32 for _ in range(32)]                               # 20 x 20 outline from (0, 0)
    for i in range(20):
        box[0][i] = box[19][i] = box[i][0] = box[i][19] = 4
    frame_code = [put([row[x0:x0 + 16] for row in box[y0:y0 + 16]]) for y0 in (0, 16) for x0 in (0, 16)]
    cursor = [r[:] for r in empty]
    for x in range(8):
        cursor[0][x] = 3
    cursor_code = put(cursor)

    # scroll2: a row's frame, 26 lines from line 3 of the top tiles to line 12 of the bottom ones
    def sc2_put(pix):
        nonlocal sc2
        if sc2 > BOARD.last("sc2") - 1:
            raise SystemExit("scroll2 range full")
        BOARD.put(gfx, "sc2", sc2, tile16(pix))
        sc2 += 1
        return sc2 - 1
    parts = []
    for top in (1, 0):
        for side in ("left", "mid", "right"):
            pix = [r[:] for r in empty]
            ly = 3 if top else 12
            for x in range(16):
                pix[ly][x] = 4
            for y in (range(3, 16) if top else range(0, 13)):
                if side == "left":
                    pix[y][0] = 4
                if side == "right":
                    pix[y][15] = 4
            parts.append(sc2_put(pix))
    open(gfx_path, "wb").write(gfx)

    set_words = [[cps_colour(mt.q4(c)) for c in (set_col[ch, v], navy, navy, set_col[ch, v])]
                 for ch in range(3) for v in range(3)]
    hh = ["/* Generated by tools/convert/build_scores.py from your own FF2 captures. */",
          "#ifndef SCORES_ASSETS_H", "#define SCORES_ASSETS_H",
          f'#define SCORES_TALL_CHARS "{TALL}"',
          f"extern const unsigned short scores_tall_code[{len(TALL)}];   /* sprites: 8 x 16 glyph at the top left */",
          f'#define SCORES_SMALL_CHARS "{SMALL}"',
          f"extern const unsigned short scores_small_code[{len(SMALL)}];  /* sprites: 8 x 8 glyph at the top left */",
          "extern const unsigned short scores_face_code[3];      /* the HUD portraits by character */",
          "extern const unsigned short scores_frame_code[4];     /* the portrait's 20 x 20 frame: 2 x 2 sprites, pen 4 */",
          f"#define SCORES_CURSOR_CODE 0x{cursor_code:04x}",
          "extern const unsigned short scores_row_code[6];       /* scroll2: the row frame's top left, top, top right, bottom left, bottom, bottom right */"]
    for i, n in enumerate(SP):
        hh.append(f"#define SCORES_SP_{n} {i}")
    hh += [f"#define SCORES_SP_N {len(SP)}",
           "extern const unsigned short scores_sp_pal[SCORES_SP_N][16];   /* sprite palettes SCORES_SP_* */",
           "extern const unsigned short scores_set_pal[3][3][4];   /* character, colour set: pens 1-4 (the text's letter, its navy edge x 2, the frames) */",
           f"#define SCORES_SPR_END 0x{spr:04x}", f"#define SCORES_SC2_END 0x{sc2:04x}", "#endif", ""]
    open(os.path.join(out, "scores_assets.h"), "w").write("\n".join(hh))

    def arr(v):
        return "{" + ", ".join(f"0x{x:04x}" for x in v) + "}"
    cc = ['#include "scores_assets.h"',
          f"const unsigned short scores_tall_code[{len(TALL)}] = {arr(tall_code)};",
          f"const unsigned short scores_small_code[{len(SMALL)}] = {arr(small_code)};",
          f"const unsigned short scores_face_code[3] = {arr(face_code)};",
          f"const unsigned short scores_frame_code[4] = {arr(frame_code)};",
          f"const unsigned short scores_row_code[6] = {arr(parts)};",
          "const unsigned short scores_sp_pal[SCORES_SP_N][16] = {"]
    for n in SP:
        cc.append("  " + arr(pals[n]) + ",")
    cc += ["};", "const unsigned short scores_set_pal[3][3][4] = {"]
    for ch in range(3):
        cc.append("  {" + ", ".join(arr(set_words[ch * 3 + v]) for v in range(3)) + "},")
    cc += ["};", ""]
    open(os.path.join(out, "scores_assets.c"), "w").write("\n".join(cc))
    print(f"sprites 0x{spr0:04x}-0x{spr - 1:04x} ({spr - spr0}), scroll2 0x{sc20:04x}-0x{sc2 - 1:04x} ({sc2 - sc20})")


if __name__ == "__main__":
    main()
