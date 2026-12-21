"""The scene between stages ($80:D160): a picture of the game's own sprite frames on black under its text.

usage: python3 -I build_scene_figs.py <assets dir> [--preview <dir>]

FF2 shows the scene's text on black (docs/re/level.md). The port adds, per scene, the characters as the game
draws them - the converted frames (assets.c frames, later_assets.c frames2: 16 x 16 pieces of gfx.bin, widened
3 / 2), the players' colours (player_pal.c variant 0: three different characters each get FF2's own) and an
enemy's sprite palette as its area loads it (later_assets.c la<area>_pal_map / la<area>_obj_ix / later_pals) -
composed once here into a scroll3 picture: scroll3 lies under scroll1 (the text) in the scene's layer order
(main.c LAYERS_CREDITS: scroll3, sprites, scroll1, scroll2), so the text scrolls over the figures, and a static
tilemap needs no sprite list. Blocks of 32 x 32, identical blocks shared, a block with more than 15 colours
reduced (reduce_colours), palettes packed (optimize_palettes), pen 15 transparent (the black backdrop).

Each scene's picture is cut on the 32 x 32 grid (its origin searched: scroll3's x / y are free) that needs the
fewest colour changes; main.c scene_figs puts its blocks at tilemap column / row 0 on and sets scroll3's x / y
so that the grid's origin falls on screen (x0, y0). Tiles go into scroll3's extension range after
ENDPIC_SC3_END (a code holding another tile skipped). Writes gfx.bin and scenefig_assets.h / .c.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from cps1_board import board  # noqa: E402
from cps1_gfx import best_palette, cps_colour_dark, encode_32, optimize_palettes, reduce_colours  # noqa: E402

BOARD = board()
MAKI, HAGGAR, CARLOS = 0x00838347, 0x01838948, 0x02838dd3      # standing frames (the ending's figures' keys)
# per scene: FF2's area ($ADC6 during the scene) and the cast: (frame key, palette: ("player", character 0 Maki / 1 Haggar / 2 Carlos),
# ("stage1", FF2 palette id) or ("later", area, FF2 palette id), x of the frame's origin (its feet) on screen, y of the origin, facing left (mirrored))
SCENES = {
    0x10: dict(cast=[                        # after area 16: "As Rolent laid on the ground..."
        (CARLOS, ("player", 2), 284, 195, True),
        (HAGGAR, ("player", 1), 214, 191, True),
        (MAKI, ("player", 0), 122, 197, False),
        (0x0e83bec3, ("later", 16, 0x2A), 188, 202, False),     # Rolent on his back (his last fall), area 16's $2A
    ]),
    0x02: dict(cast=[                                          # after area 2: "After defeating Won Won ... Won Won told them"
        (MAKI, ("player", 0), 96, 199, False),
        (HAGGAR, ("player", 1), 300, 193, True),
        (CARLOS, ("player", 2), 250, 197, True),
        (0x0a83b4a1, ("stage1", 0x10), 172, 204, False),         # Won Won on the ground, head and shoulders raised; the
    ]),                                                          # stage 1 boss's palette id $10 (assets.c pal_map)
}


def _array(src, name):
    m = re.search(re.escape(name) + r"(?:\[[^\]]*\])+\s*=\s*\{(.*?)\};", src, re.S)
    if not m:
        raise SystemExit(f"no array {name}")
    return [int(v, 0) for v in re.findall(r"0x[0-9a-fA-F]+|\d+", re.sub(r"/\*.*?\*/", "", m.group(1), flags=re.S))]


def _frames(src, table):
    pieces = {}
    for m in re.finditer(r"static const Piece (\w+)\[\d+\] = \{(.*?)\};", src, re.S):
        pieces[m.group(1)] = [tuple(int(v, 0) for v in t) for t in re.findall(r"\{(-?\d+), (-?\d+), (0x[0-9a-f]+)\}", m.group(2))]
    m = re.search(r"const Frame " + table + r"\[[^\]]*\] = \{(.*?)\};", src, re.S)
    return {int(k, 16): pieces[p] for k, n, p in re.findall(r"\{(0x[0-9a-f]+)UL, (\d+), (\w+)", m.group(1))}


def word_rgb(w):
    """a palette word as the board shows it (n x $11 x ($0F + 2 x brightness) / $2D: cps1_gfx.cps_colour_dark's
    words below full brightness, e.g. Maki's colour 15, $3111)"""
    b = 0x0F + 2 * (w >> 12)
    return tuple(round(((w >> s) & 15) * 0x11 * b / 0x2D) for s in (8, 4, 0))


def tile16(gfx, code):
    o = BOARD.gfx_offset("spr", code)
    d = gfx[o:o + 128]
    return [[sum(((d[r * 8 + h * 4 + pl] >> (7 - i)) & 1) << pl for pl in range(4)) for h in range(2) for i in range(8)]
            for r in range(16)]


def compose(sc, frames, gfx, pal_of):
    """the scene's figures as {(x, y): word} on screen (x 0-383, lines 16-207: the scene shows no more), farther
    figures first (the game draws the nearer, larger y, in front); within a frame the earlier pieces in front"""
    pix = {}
    for key, pal, x, y, left in sorted(sc["cast"], key=lambda c: c[3]):
        words = pal_of(pal)
        for dx, dy, code in reversed(frames[key]):
            t = tile16(gfx, code)
            for r in range(16):
                for c in range(16):
                    pen = t[r][15 - c if left else c]
                    if pen == 15:
                        continue
                    X, Y = x + (-dx - 16 + c if left else dx + c), y + dy + r
                    if 0 <= X < 384 and 16 <= Y < 208:
                        pix[X, Y] = words[pen]
    return pix


def grid_blocks(rgb, x0, y0):
    """the picture cut on the 32 x 32 grid whose blocks start at screen (x0 + 32 i, y0 + 32 j): {(i, j): block}"""
    out = {}
    for (x, y), c in rgb.items():
        i, j = (x - x0) // 32, (y - y0) // 32
        out.setdefault((i, j), [[None] * 32 for _ in range(32)])[(y - y0) % 32][(x - x0) % 32] = c
    return out


def excess(rgb, x0, y0):
    """colours over 15 summed over the grid's blocks (0: every block fits one palette as it is)"""
    cols = {}
    for (x, y), c in rgb.items():
        cols.setdefault(((x - x0) // 32, (y - y0) // 32), set()).add(c)
    return sum(max(0, len(v) - 15) for v in cols.values()), len(cols)


def fit(rgb, x0, y0):
    blocks = grid_blocks(rgb, x0, y0)
    weights = {}
    for c in rgb.values():
        weights[c] = weights.get(c, 0) + 1
    keys = sorted(blocks)
    changed = 0
    for k in keys:
        b = blocks[k]
        cs = {c for r in b for c in r if c}
        if len(cs) > 15:
            m = reduce_colours(cs, 15, weights)
            changed += sum(1 for r in b for c in r if c and m[c] != c)
            blocks[k] = [[m[c] if c else None for c in r] for r in b]
    sets = [{c for r in blocks[k] for c in r if c} for k in keys]
    pals = optimize_palettes(sets, limit=32, size=15, weights=weights)
    placed = {}
    for k, cs in zip(keys, sets):
        pi, m, _ = best_palette(cs, pals, weights)
        changed += sum(1 for r in blocks[k] for c in r if c and m[c] != c)
        placed[k] = (pi, tuple(tuple(15 if c is None else pals[pi].index(m[c]) for c in r) for r in blocks[k]))
    return changed, pals, placed


def free_code(gfx, code, data, last):
    while True:
        if code > last:
            raise SystemExit("scroll3 extension range full")
        o = BOARD.gfx_offset("sc3", code)
        old = gfx[o:o + len(data)]
        if old == b"\xff" * len(data) or old == data:
            return code
        code += 1


def main():
    out = sys.argv[1]
    preview = sys.argv[sys.argv.index("--preview") + 1] if "--preview" in sys.argv else None
    assets = open(os.path.join(out, "assets.c")).read()
    later = open(os.path.join(out, "later_assets.c")).read()
    pp = open(os.path.join(out, "player_pal.c")).read()
    frames = _frames(assets, "frames")
    frames.update(_frames(later, "frames2"))
    player = _array(pp, "const unsigned short player_pal")
    later_pals = _array(later, "const unsigned short later_pals")

    def pal_of(p):
        if p[0] == "player":
            return player[p[1] * 48:p[1] * 48 + 16]
        if p[0] == "stage1":
            slot = _array(assets, "const unsigned char pal_map")[p[1]]
            return _array(assets, "const unsigned short palette_obj")[slot * 16:slot * 16 + 16]
        _, area, pid = p
        slot = _array(later, f"const unsigned char la{area}_pal_map")[pid]
        ix = _array(later, f"const unsigned short la{area}_obj_ix")[slot]
        return later_pals[ix * 16:ix * 16 + 16]

    hdr = open(os.path.join(out, "endpic_assets.h")).read()
    code = int(re.search(r"ENDPIC_SC3_END (0x[0-9a-fA-F]+)", hdr).group(1), 16)
    first, last = code, next(b for a, b in BOARD.ranges["sc3"] if a <= code <= b)
    gfx_path = os.path.join(out, "gfx.bin")
    gfx = BOARD.load_gfx(gfx_path)
    tiles = {}
    scenes = []
    for area, sc in sorted(SCENES.items()):
        pix = compose(sc, frames, gfx, pal_of)
        rgb = {k: word_rgb(w) for k, w in pix.items()}
        # the grid's origin (scroll3's x / y are free): the one needing the fewest colour changes, then the fewest
        # blocks; the colour fit on the best few of the colour-count ranking
        top = min(y for _, y in rgb)
        cand = sorted(((excess(rgb, -ox, top - oy), ox, oy) for ox in range(32) for oy in range(32)))[:12]
        best = None
        for (ex, nb), ox, oy in cand:
            changed, pals, placed = fit(rgb, -ox, top - oy)
            k = (changed, len(placed), len(pals))
            if best is None or k < best[0]:
                best = (k, -ox, top - oy, pals, placed)
        (changed, nblocks, npal), x0, y0, pals, placed = best
        rows = max(j for _, j in placed) + 1
        cols = max(i for i, _ in placed) + 1
        cells = {}
        for (i, j), (pi, pens) in placed.items():
            if pens not in tiles:
                data = encode_32([list(r) for r in pens])
                code = free_code(gfx, code, data, last)
                BOARD.put(gfx, "sc3", code, data)
                tiles[pens] = code
                code += 1
            cells[i, j] = (tiles[pens], pi)
        words = []
        for p in pals:
            words += [cps_colour_dark(c) for c in p] + [0] * (16 - len(p))
        print(f"scene after area ${area:02X}: grid origin ({x0}, {y0}), {cols} x {rows} blocks of 32 x 32 ({nblocks} used, "
              f"{len({c for c, _ in cells.values()})} tiles), {npal} palettes, {changed}/{len(rgb)} pixels changed by the fit")
        scenes.append((area, x0, y0, cols, rows, cells, words, npal))
        if preview:
            from PIL import Image
            os.makedirs(preview, exist_ok=True)
            im = Image.new("RGB", (384, 224))
            px = im.load()
            for (i, j), (pi, pens) in placed.items():
                for r in range(32):
                    for c in range(32):
                        X, Y = x0 + 32 * i + c, y0 + 32 * j + r
                        if pens[r][c] != 15 and 0 <= X < 384 and 0 <= Y < 224:
                            px[X, Y] = pals[pi][pens[r][c]]
            im.save(os.path.join(preview, f"scene_{area:02x}.png"))
    open(gfx_path, "wb").write(gfx)
    with open(os.path.join(out, "scenefig_assets.h"), "w") as f:
        f.write("/* generated by tools/convert/build_scene_figs.py */\n#ifndef SCENEFIG_ASSETS_H\n#define SCENEFIG_ASSETS_H\n"
                f"#define SCENEFIG_N {len(scenes)}\n"
                f"#define SCENEFIG_SC3_END 0x{code:04x}\n"
                "typedef struct {\n"
                "    unsigned char area;                 /* FF2's $ADC6 during the scene */\n"
                "    unsigned char cols, rows;           /* scroll3 tilemap columns 0..cols-1, rows 0..rows-1 (32 x 32) */\n"
                "    unsigned char npal;                 /* scroll3 palettes 0..npal-1 */\n"
                "    short x0, y0;                       /* the screen x and line of tilemap column 0, row 0's corner */\n"
                "    const unsigned long *cells;         /* rows x cols: code << 16 | palette (0: blank) */\n"
                "    const unsigned short *pal;          /* npal x 16 palette words */\n"
                "} SceneFig;\n"
                "extern const SceneFig scenefig[SCENEFIG_N];\n#endif\n")
    with open(os.path.join(out, "scenefig_assets.c"), "w") as f:
        f.write("/* generated by tools/convert/build_scene_figs.py */\n#include \"scenefig_assets.h\"\n")
        for area, x0, y0, cols, rows, cells, words, npal in scenes:
            f.write(f"static const unsigned long sf{area:02x}_cells[{cols * rows}] = {{\n")
            for j in range(rows):
                f.write("  " + ", ".join(f"0x{(cells[i, j][0] << 16) | cells[i, j][1]:08x}UL" if (i, j) in cells else "0"
                                         for i in range(cols)) + ",\n")
            f.write("};\n")
            f.write(f"static const unsigned short sf{area:02x}_pal[{len(words)}] = {{\n")
            for i in range(0, len(words), 16):
                f.write("  " + ", ".join(f"0x{w:04x}" for w in words[i:i + 16]) + ",\n")
            f.write("};\n")
        f.write("const SceneFig scenefig[SCENEFIG_N] = {\n")
        for area, x0, y0, cols, rows, cells, words, npal in scenes:
            f.write(f"  {{0x{area:02x}, {cols}, {rows}, {npal}, {x0}, {y0}, sf{area:02x}_cells, sf{area:02x}_pal}},\n")
        f.write("};\n")
    print(f"scene figures: {len(scenes)} scene(s), {len(tiles)} scroll3 tiles (codes 0x{first:04x}-0x{code - 1:04x})")


if __name__ == "__main__":
    main()
