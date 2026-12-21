"""FF2's character select screen for CPS-1, widened, extended to three players.

usage: python3 -I build_select.py <assets dir> --rom <ff2.sfc> <table> --screen <name>
           --frame <n>:<name>:<x>...

  <table>    tools/rombuild/recorded/rb23_select.tsv (d_screens format; built from the ROM by
             tools/rombuild/rb23_screens.py)
  --screen   the table's screen <name>: the background is its BG layers drawn without sprites
             (rb23_screens.render_layers)
  --frame    player n's frame (1, 2): the OAM entries of the table's screen <name> over their ROM cels,
             at screen x

Run after build_sandbox_assets.py and build_hud3.py (the tiles go after the
stage's scroll2 tiles and the 3-player HUD's sprites). FF2's two-player select
screen:
  - the screen (title, names, portraits, heights and weights) is FF2's
    picture with no cursor frame on it. Widened
    1.5 times like the rest of the game (screen pixel X shows FF2 pixel
    2X / 3) but for the three names (lines 40-55), which are copied 1:1: each
    name's 80-pixel column (its portrait's) centred on the widened column,
    the rest of those lines black as FF2's (a name pixel the colour fit would
    change stops the run); converted to scroll2 16 x 16 tiles: 24 x 14 blocks, colours
    taken to CPS-1's 4 bits, a block of more than 15 colours reduced to its
    15 that cost least (cps1_gfx.reduce_colours, by pixel count), 32
    palettes of 15 colours fitted by pixel count (cps1_gfx.optimize_palettes),
    every block opaque;
  - the cursor frame is FF2's sprite frame (OAM entries of palette 6 in the
    frame's 80 x 128 box at x, line 48; sprite characters at VRAM word
    $6000), "1.PLAYER" and "2.PLAYER" from FF2; "3.PLAYER" is the
    "2.PLAYER" frame with its digit replaced by a 3 drawn in the label
    font's two colours. Widened to 120 x 128 and cut into 16 x 16 sprite
    tiles (empty ones left out).

Writes the tiles into <assets dir>/gfx.bin and select_assets.h / select_assets.c.

load_bg and frame_image's dump-prefix source read recordings (screenshots, Mesen dumps): only
tools/rombuild/rb23_recorded.py uses them, to check the table against the recordings.
"""
import os
import re
import sys
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from cps1_gfx import best_palette, cps_colour, encode_16, optimize_palettes, reduce_colours  # noqa: E402
from snes_ppu import draw_sprite, oam_entries  # noqa: E402
from cps1_board import board  # noqa: E402

BOARD = board()   # the graphics layout (cps1_board.py, CPS1_BOARD)
SC2_LAST = BOARD.last("sc2") - 1   # the last code stays the blank tile
SPR_LAST = BOARD.last("spr")
OBJ_BASE = 0x6000            # FF2's sprite characters on this screen (VRAM words)
NAME_Y = (40, 56)            # FF2's three names (BG1 rows 5-6, nothing else on those lines)
NAME_X = (8, 88, 168)        # each name's column, 80 pixels: the portrait under it
FRAME_W, FRAME_H, FRAME_Y = 80, 128, 48
DIGIT_X, DIGIT_Y = 9, 116    # the label's digit in a frame (7 x 8 pixels)
# a 3 in the label font, in the 2's cell: white strokes ('6'), the shadow
# ('2') one pixel below-right of a stroke as the 2's, '4' the label's ground
THREE = ["4666644",
         "6622664",
         "4224662",
         "4466622",
         "4442664",
         "6644662",
         "4666622",
         "4422224"]


def q4(c):
    return tuple((x >> 4) * 17 for x in c)


def load_bg(specs):
    """a screenshot splice: specs "<x0>:<x1>:<png>", FF2 screen columns x0..x1-1 from that screenshot"""
    from PIL import Image
    img = None
    for spec in specs:
        x0, x1, path = spec.split(":", 2)
        im = Image.open(path).convert("RGB")
        if img is None:
            img = im.copy()
        img.paste(im.crop((int(x0), 0, int(x1), im.size[1])), (int(x0), 0))
    return img


def frame_image(src, x):
    """the cursor frame's pixels ((r, g, b) or None) in its 80 x 128 box; src: a dump prefix or
    (vram, cgram, oam)"""
    from PIL import Image
    if isinstance(src, str):
        oam = open(src + ".oam", "rb").read()
        vram = open(src + ".vram", "rb").read()
        cg = open(src + ".cgram", "rb").read()
    else:
        vram, cg, oam = src[:3]
    img = Image.new("RGBA", (512, 256), (0, 0, 0, 0))
    for e in reversed(oam_entries(oam, 3)):
        if e["pal"] == 6 and x <= e["x"] < x + FRAME_W and FRAME_Y <= e["y"] < FRAME_Y + FRAME_H:
            draw_sprite(img, dict(e), vram, cg, OBJ_BASE, 0x1000)
    px = img.load()
    return [[px[x + i, FRAME_Y + j][:3] if px[x + i, FRAME_Y + j][3] else None for i in range(FRAME_W)]
            for j in range(FRAME_H)]


def with_three(fr):
    """the 2.PLAYER frame with a 3 for the 2 (the label's colours by role)"""
    ground = fr[DIGIT_Y][DIGIT_X]
    white = fr[DIGIT_Y][DIGIT_X + 1]          # the 2's top stroke
    shade = fr[DIGIT_Y + 7][DIGIT_X + 1]      # its bottom shadow
    out = [list(r) for r in fr]
    roles = {"4": ground, "6": white, "2": shade}
    for j, row in enumerate(THREE):
        for i, ch in enumerate(row):
            out[DIGIT_Y + j][DIGIT_X + i] = roles[ch]
    return out


def main():
    args = sys.argv[1:]
    out = args.pop(0)
    frames = {}
    rom = table = screen = None
    while args:
        k = args.pop(0)
        if k == "--rom":
            rom, table = args.pop(0), args.pop(0)
        elif k == "--screen":
            screen = args.pop(0)
        elif k == "--frame":
            n, prefix, x = args.pop(0).split(":")
            frames[int(n)] = (prefix, int(x))
        else:
            raise SystemExit(f"unknown argument {k}")
    if rom is None:
        raise SystemExit("need --rom <ff2.sfc> <table>")
    sys.path.insert(0, os.path.join(HERE, "..", "rombuild"))   # the table's screens
    import ff2_image
    import d_screens
    import rb23_screens
    rom = ff2_image.load_rom(rom)
    table = d_screens.Table(table)
    if screen is None:
        raise SystemExit("need --screen <name>")
    vram, cg, _, regs = table.dump(rom, screen)
    bg = rb23_screens.render_layers(vram, cg, regs)
    frames = {n: (table.dump(rom, name), x) for n, (name, x) in frames.items()}
    if sorted(frames) != [1, 2]:
        raise SystemExit("need --frame 1:... and --frame 2:...")
    report = open(os.path.join(out, "report.txt")).read()
    sc2_first = BOARD.first("sc2") + int(re.search(r"stage tiles, all areas: scroll2 (\d+) of", report).group(1))
    h3 = open(os.path.join(out, "hud3_assets.h")).read()
    spr_first = int(re.search(r"HUD3_SPR_END 0x([0-9a-f]+)", h3).group(1), 16)
    gfx_path = os.path.join(out, "gfx.bin")
    gfx = BOARD.load_gfx(gfx_path)

    # the screen
    W, H = 384, 224
    src = bg.load()
    wide = [[q4(src[(2 * X) // 3, y]) for X in range(W)] for y in range(H)]
    # the names 1:1, not widened: each name's 80-pixel column copied as it is, centred on the widened column
    # (so each name keeps FF2's place in its column), the rest of the lines black as FF2's
    black = src[0, NAME_Y[0]]
    for y in list(range(NAME_Y[0] - 4, NAME_Y[0])) + list(range(NAME_Y[1], NAME_Y[1] + 4)):
        if any(src[x, y] != black for x in range(256)):
            raise SystemExit(f"select screen: line {y} next to the names is not blank")
    names = {}
    for y in range(*NAME_Y):
        if any(src[x, y] != black for x in range(256) if not any(c <= x < c + 80 for c in NAME_X)):
            raise SystemExit(f"select screen: line {y} has pixels outside the names' columns")
        wide[y] = [q4(black)] * W
        for c in NAME_X:
            x0 = 3 * c // 2 + 20
            for i in range(80):
                wide[y][x0 + i] = q4(src[c + i, y])
                if src[c + i, y] != black:
                    names[(x0 + i, y)] = wide[y][x0 + i]
    weights = Counter(c for row in wide for c in row)
    blocks = []
    for by in range(H // 16):
        for bx in range(W // 16):
            pix = [wide[by * 16 + j][bx * 16:bx * 16 + 16] for j in range(16)]
            blocks.append(pix)
    reduced = 0
    for n, b in enumerate(blocks):                      # a block with more than 15 colours: its 15 that cost least
        cs = set(c for r in b for c in r)
        if len(cs) > 15:
            m = reduce_colours(cs, 15, weights)
            blocks[n] = [[m[c] for c in r] for r in b]
            reduced += sum(1 for r in b for c in r if m[c] != c)
    sets = [set(c for r in b for c in r) for b in blocks]
    pals = optimize_palettes(sets, limit=32, size=15, weights=weights)
    if any(len(p) > 15 for p in pals):
        raise SystemExit("a palette over 15 colours")
    tiles, codes, bpal = {}, [], []
    code = sc2_first
    changed = reduced
    for b, cs in zip(blocks, sets):
        pi, m, _ = best_palette(cs, pals, weights)
        p = pals[pi]
        pens = [[p.index(m[c]) for c in r] for r in b]
        changed += sum(1 for r in b for c in r if m[c] != c)
        data = bytes(encode_16(pens))
        if data not in tiles:
            if code > SC2_LAST:
                raise SystemExit("scroll2 region full")
            BOARD.put(gfx, "sc2", code, data)
            tiles[data] = code
            code += 1
        codes.append(tiles[data])
        bpal.append(pi)
    sc2_end = code
    for (x, y), c in names.items():                     # the names' colours exactly as FF2's (4 bits a channel)
        n = (y // 16) * (W // 16) + x // 16
        b = blocks[n]
        if b[y % 16][x % 16] != c or c not in pals[bpal[n]]:
            raise SystemExit(f"select screen: a name pixel ({x}, {y}) changed by the colour fit")
    pal_words = []
    for p in pals:
        pal_words += [cps_colour(c) for c in p] + [0] * (16 - len(p))
    pal_words += [0] * (512 - len(pal_words))

    # the cursor frames
    f1 = frame_image(*frames[1])
    f2 = frame_image(*frames[2])
    f3 = with_three(f2)
    colours = sorted({c for f in (f1, f2, f3) for r in f for c in r if c is not None})
    obj_cols = sorted({q4(c) for c in colours})
    if len(obj_cols) > 15:
        raise SystemExit("frame colours do not fit one palette")
    scode = spr_first
    stiles = {}
    frame_tiles = []
    for fr in (f1, f2, f3):
        wide_f = [[fr[j][(2 * X) // 3] for X in range(FRAME_W * 3 // 2)] for j in range(FRAME_H)]
        lst = []
        for ty in range(0, FRAME_H, 16):
            for tx in range(0, len(wide_f[0]), 16):
                pens = [[15] * 16 for _ in range(16)]
                used = False
                for j in range(16):
                    for i in range(16):
                        X = tx + i
                        c = wide_f[ty + j][X] if X < len(wide_f[0]) else None
                        if c is not None:
                            pens[j][i] = obj_cols.index(q4(c))
                            used = True
                if not used:
                    continue
                data = bytes(encode_16(pens))
                if data not in stiles:
                    if scode > SPR_LAST:
                        raise SystemExit("sprite region full")
                    BOARD.put(gfx, "spr", scode, data)
                    stiles[data] = scode
                    scode += 1
                lst.append((tx, ty, stiles[data]))
        frame_tiles.append(lst)
    open(gfx_path, "wb").write(gfx)
    obj_pal = [cps_colour(c) for c in obj_cols] + [0] * (16 - len(obj_cols))

    # frame x on screen (FF2's three portraits at 8, 88, 168), widened
    fx = [(x * 3) // 2 for x in (8, 88, 168)]
    nt = max(len(t) for t in frame_tiles)

    def arr(ctype, name, vals, per=16):
        lines = [f"const {ctype} {name}[{len(vals)}] = {{"]
        for i in range(0, len(vals), per):
            lines.append("  " + ", ".join(f"0x{v:04x}" for v in vals[i:i + per]) + ",")
        return "\n".join(lines + ["};"])
    open(os.path.join(out, "select_assets.h"), "w").write(
        "/* Generated by tools/convert/build_select.py from your own FF2 captures. */\n"
        "#ifndef SELECT_ASSETS_H\n#define SELECT_ASSETS_H\n"
        "#define SELECT_BG_W 24\n#define SELECT_BG_H 14\n"
        "extern const unsigned short select_bg_code[SELECT_BG_W * SELECT_BG_H];   /* scroll2 codes, screen blocks row by row */\n"
        "extern const unsigned char select_bg_pal[SELECT_BG_W * SELECT_BG_H];     /* their scroll2 palettes */\n"
        "extern const unsigned short select_sc2_pal[512];   /* scroll2 palettes 0-31 for the screen */\n"
        "extern const unsigned short select_obj_pal[16];    /* the frames' sprite palette */\n"
        f"#define SELECT_FRAME_TILES {nt}\n"
        "typedef struct { unsigned char dx, dy; unsigned short code; } SelectTile;\n"
        "extern const SelectTile select_frame[3][SELECT_FRAME_TILES];   /* players 1-3's frames (code 0: none) */\n"
        f"#define SELECT_FRAME_Y {FRAME_Y}\n"
        f"#define SELECT_FRAME_W {FRAME_W * 3 // 2}\n"
        "extern const unsigned short select_frame_x[3];   /* screen x of the frame at each portrait */\n"
        f"#define SELECT_SC2_FIRST 0x{sc2_first:04x}\n#define SELECT_SC2_END 0x{sc2_end:04x}\n"
        f"#define SELECT_SPR_FIRST 0x{spr_first:04x}\n#define SELECT_SPR_END 0x{scode:04x}\n"
        "#endif\n")
    ft = []
    for lst in frame_tiles:
        row = [f"{{{dx}, {dy}, 0x{c:04x}}}" for dx, dy, c in lst] + ["{0, 0, 0}"] * (nt - len(lst))
        ft.append("  {" + ", ".join(row) + "},")
    open(os.path.join(out, "select_assets.c"), "w").write(
        '#include "select_assets.h"\n'
        + arr("unsigned short", "select_bg_code", codes) + "\n"
        + "const unsigned char select_bg_pal[%d] = {\n" % len(bpal)
        + "\n".join("  " + ", ".join(str(v) for v in bpal[i:i + 24]) + "," for i in range(0, len(bpal), 24)) + "\n};\n"
        + arr("unsigned short", "select_sc2_pal", pal_words) + "\n"
        + arr("unsigned short", "select_obj_pal", obj_pal) + "\n"
        + "const SelectTile select_frame[3][SELECT_FRAME_TILES] = {\n" + "\n".join(ft) + "\n};\n"
        + "const unsigned short select_frame_x[3] = {" + ", ".join(str(x) for x in fx) + "};\n")
    total = W * H
    print(f"select: {len(tiles)} scroll2 tiles (0x{sc2_first:04x}-0x{sc2_end - 1:04x}) in {len(pals)} palettes, "
          f"{changed}/{total} pixels changed by the fit ({100 * changed / total:.1f}%); frames "
          f"{[len(t) for t in frame_tiles]} sprite tiles, {scode - spr_first} unique "
          f"(0x{spr_first:04x}-0x{scode - 1:04x}), {len(obj_cols)} colours")


if __name__ == "__main__":
    main()
