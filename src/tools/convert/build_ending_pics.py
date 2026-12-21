"""The ending's pictures (scenes $20 and $21: areas 32 and 33, difficulty 1; the harder endings' scenes after
them) as static CPS-1 tilemaps.

usage: python3 -I build_ending_pics.py <assets dir> --rom <ff2.sfc> <d_ending_pics table>

The scenes' VRAM and CGRAM from the ROM (tools/rombuild/d_screens.py: the area's loads, the tilemap screens
from the area map's pages, the logo's rows, the palette set); the scenes, their areas and the columns kept
from the table (tools/rombuild/recorded/d_ending_pics.tsv, its 'pick' rows).

The table's scenes: $20 (area 32), $21 (33), then the harder endings' $22 (34), $23 (35), $23 + 1 (36) and
state 10's $18 (24), each converted the same way; the runtime picks a scene by its area (endpic_area). A
scene's pick columns keep only the map columns FF2's 256-pixel screen shows of each layer (BG1's, BG2's: "a"
the x scroll, columns a to a + 255; "a-b" those columns, for a layer that moves; "-": every column): the
wider CPS-1 screen shows the ending unwidened, so the rest of FF2's 512-pixel maps (VRAM left from earlier
scenes, a wrapped copy) would show at its sides. Scene $23 + 1's sky (area 36) moves from x $100 a pixel
every 12 frames over the scene and shows only in the hole of BG1's frame (screen x 64-191): columns 320-527.

Each scene is FF2's BG1 (map word $5000) and BG2 (map word $5800), 512 x 256 each (64 x 32 tiles, 4 bpp,
characters at word 0), static over the scene; the director only scrolls them (World.cam_x, Level.cam2_x).
BG1 (Maki; Genryusai's portrait) becomes scroll2 (16 x 16 tiles), BG2 (the blue band; the rounded box)
scroll3 (32 x 32), unwidened (as the ending's text): the runtime repeats the 512-pixel map across the
tilemaps (scroll2 1,024 pixels, scroll3 2,048) as FF2's layers wrap. Colours to CPS-1's 4 bits, each
layer's tiles packed into at most 32 palettes (optimize_palettes), SNES colour 0 transparent (pen 15),
identical tiles shared. Codes after the later areas' (LATER_SC2_END / LATER_SC3_END of later_assets.h),
skipping any that hold other tiles.

Writes the tiles into <assets dir>/gfx.bin and endpic_assets.h / endpic_assets.c: per scene the cells
of a 512 x 256 map (scroll2 32 x 16, scroll3 16 x 8: code, attribute) and the palettes.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from cps1_board import board  # noqa: E402
from cps1_gfx import best_palette, encode_16, encode_32, optimize_palettes, reduce_colours  # noqa: E402
from snes_ppu import decode_tile, palette  # noqa: E402

BOARD = board()
MAPS = (0x5000, 0x5800)            # BG1, BG2 tilemaps (VRAM words), 64 x 32 tiles each
LAYERS = (("sc2", 16, encode_16), ("sc3", 32, encode_32))


def layer_pixels(vram, cg, map_word):
    """512 x 256 of CPS-1 4-bit colours (r, g, b), None where transparent."""
    pal = palette(cg)
    px = [[None] * 512 for _ in range(256)]
    for ty in range(32):
        for tx in range(64):
            a = ((map_word + (tx >> 5) * 0x400 + ty * 32 + (tx & 31)) * 2) & 0xFFFF
            e = vram[a] | (vram[a + 1] << 8)
            rows = decode_tile(vram, (e & 0x3FF) * 32, 4)
            pn, hf, vf = (e >> 10) & 7, (e >> 14) & 1, (e >> 15) & 1
            for y in range(8):
                for x in range(8):
                    c = rows[7 - y if vf else y][7 - x if hf else x]
                    if c:
                        r, g, b = pal[pn * 16 + c]
                        q = ((r >> 4) << 4, (g >> 4) << 4, (b >> 4) << 4)
                        if q == (0, 0, 0) and max(r, g, b) >= 4:
                            q = (r, g, b)                  # a dark colour 4 bits make black: kept (dark_word)
                        px[ty * 8 + y][tx * 8 + x] = q
    return px


def free_code(gfx, layer, code, data):
    """The first code from `code` whose tile is blank or already holds `data` (an earlier run's; an
    asset folder can keep tiles past the later areas' end from an older, larger conversion)."""
    while True:
        o = BOARD.gfx_offset(layer, code)
        old = gfx[o:o + len(data)]
        if old == b"\xff" * len(data) or old == data:
            return code
        code += 1


def convert(px, layer, size, enc, gfx, next_code):
    """cells (code, attr) row-major, palettes (lists of colours), next free code."""
    cols, rows = 512 // size, 256 // size
    blocks, sets, weights = [], [], {}
    for r in range(rows):
        for c in range(cols):
            b = [px[r * size + y][c * size:(c + 1) * size] for y in range(size)]
            cs = {p for row in b for p in row if p is not None}
            for row in b:
                for p in row:
                    if p is not None:
                        weights[p] = weights.get(p, 0) + 1
            blocks.append((b, set(cs)))
            if len(cs) > 15:                               # a block over several SNES palettes
                cs = set(reduce_colours(cs, 15, weights).values())
            if cs:
                sets.append(cs)
    pals = optimize_palettes(sets, 32, 15, weights)
    assert len(pals) <= 32 and all(len(p) <= 15 for p in pals), (layer, [len(p) for p in pals])
    cells, seen = [], {}
    for b, cs in blocks:
        if not cs:
            cells.append((BOARD.last(layer), 0))
            continue
        pi, m, _ = best_palette(cs, pals, weights)
        pens = tuple(tuple(15 if p is None else pals[pi].index(m[p]) for p in row) for row in b)
        if pens not in seen:
            data = enc(pens)
            next_code = free_code(gfx, layer, next_code, data)
            BOARD.put(gfx, layer, next_code, data)
            seen[pens] = next_code
            next_code += 1
        cells.append((seen[pens], pi))
    return cells, pals, next_code, len(seen)


def dark_word(c):
    """a colour below CPS-1's first 4-bit step (every channel under 16, as layer_pixels keeps it, e.g. scene
    $23 + 1's frame, SNES 1, 1, 1): pen 1 in the channels at half the brightest or more and the brightness
    nibble that brings 17 nearest it (MAME's and the board's level: value x $11 x ($0F + 2 x nibble) / $2D)"""
    v = max(c)
    b = max(0, min(15, round((v * 0x2D / 17 - 0x0F) / 2)))
    return (b << 12) | sum(1 << s for ch, s in zip(c, (8, 4, 0)) if 2 * ch >= v)


def words(pals):
    from cps1_gfx import cps_colour
    out = []
    for p in pals:
        out += [dark_word(c) if max(c) < 16 else cps_colour(c) for c in p] + [0] * (16 - len(p))
    return out


def rom_scenes(rom_path, table):
    """[(area, label, vram, cgram, scroll or None)] from the ROM and the table"""
    sys.path.insert(0, os.path.join(HERE, "..", "rombuild"))
    import d_screens as ds
    import ff2_image as fi
    rom = fi.load_rom(rom_path)
    t = ds.Table(table)
    out = []
    for name in t.order:
        area, a, b = t.screens[name]["extra"]["pick"][0]
        vram, cg, _, _ = t.dump(rom, name)
        scroll = None if a == "-" else [tuple(int(x) for x in v.split("-")) if "-" in v else (int(v), int(v) + 255)
                                        for v in (a, b)]
        out.append((int(area), name, vram, cg, scroll))
    return out


def main():
    if len(sys.argv) != 5 or sys.argv[2] != "--rom":
        raise SystemExit("usage: build_ending_pics.py <assets dir> --rom <ff2.sfc> <d_ending_pics table>")
    out = sys.argv[1]
    loaded = rom_scenes(sys.argv[3], sys.argv[4])
    scenes = [(area, label) for area, label, _, _, _ in loaded]
    ns = len(scenes)
    hdr = open(os.path.join(out, "later_assets.h")).read()
    code = {"sc2": int(re.search(r"LATER_SC2_END (0x[0-9a-fA-F]+)", hdr).group(1), 16),
            "sc3": int(re.search(r"LATER_SC3_END (0x[0-9a-fA-F]+)", hdr).group(1), 16)}
    first = dict(code)
    gfx_path = os.path.join(out, "gfx.bin")
    gfx = BOARD.load_gfx(gfx_path)
    res = []
    for _, label, vram, cg, scroll in loaded:
        scene = []
        for k, ((layer, size, enc), mw) in enumerate(zip(LAYERS, MAPS)):
            px = layer_pixels(vram, cg, mw)
            if scroll:
                for row in px:
                    a, b = scroll[k]
                    for x in range(512):
                        if (x - a) % 512 > b - a:
                            row[x] = None
            cells, pals, code[layer], n = convert(px, layer, size, enc, gfx, code[layer])
            scene.append((cells, pals))
            print(f"{label} {layer}: {n} tiles, {len(pals)} palettes")
        res.append(scene)
    solid = encode_16([[0] * 16 for _ in range(16)])     # an opaque pen-0 tile: the credits' masks (main.c)
    code["sc2"] = free_code(gfx, "sc2", code["sc2"], solid)
    BOARD.put(gfx, "sc2", code["sc2"], solid)
    solid_code = code["sc2"]
    code["sc2"] += 1
    m = re.search(r"LATER_SPR_END (0x[0-9a-fA-F]+)", hdr)  # the same tile as a sprite: scene $23's credits' masks
    spr_solid = free_code(gfx, "spr", int(m.group(1), 16), solid) if m else None
    if spr_solid is not None:
        BOARD.put(gfx, "spr", spr_solid, solid)
    for layer in ("sc2", "sc3"):
        BOARD.gfx_offset(layer, code[layer] - 1)          # still inside a range
    open(gfx_path, "wb").write(gfx)
    # each layer of a scene as the rectangle of its cells that are not blank (row-major: code, attribute),
    # the palettes as one list (scroll2's then scroll3's of each scene)
    cols = {"sc2": 32, "sc3": 16}
    rects, cells_all, pal_all, pal_at = {"sc2": [], "sc3": []}, {"sc2": [], "sc3": []}, [], []
    for s in res:
        ats = []
        for (layer, _, _), (cells, pals) in zip(LAYERS, s):
            n = cols[layer]
            used = [i for i, (c, a) in enumerate(cells) if c != BOARD.last(layer) or a]
            if used:
                r0, r1 = min(i // n for i in used), max(i // n for i in used)
                c0, c1 = min(i % n for i in used), max(i % n for i in used)
            else:
                r0, r1, c0, c1 = 0, -1, 0, -1
            rects[layer].append((r0, r1 - r0 + 1, c0, c1 - c0 + 1, len(cells_all[layer]) // 2))
            for r in range(r0, r1 + 1):
                for c in range(c0, c1 + 1):
                    cells_all[layer] += list(cells[r * n + c])
            ats.append(len(pal_all))
            pal_all += words(pals)
        pal_at.append(ats)
    with open(os.path.join(out, "endpic_assets.h"), "w") as f:
        f.write("/* generated by tools/convert/build_ending_pics.py */\n#ifndef ENDPIC_ASSETS_H\n#define ENDPIC_ASSETS_H\n"
                "#define ENDING_PICS 1\n"
                f"#define ENDPIC_SCENES {ns}\n"
                "extern const unsigned char endpic_area[ENDPIC_SCENES];   /* each scene's area ($ADC6) */\n"
                f"#define ENDPIC_SC2_END 0x{code['sc2']:04x}\n#define ENDPIC_SC3_END 0x{code['sc3']:04x}\n"
                f"#define ENDPIC_SC2_SOLID 0x{solid_code:04x}   /* scroll2: every pixel pen 0 */\n"
                + (f"#define ENDPIC_SPR_SOLID 0x{spr_solid:04x}   /* a sprite: every pixel pen 0 */\n" if spr_solid is not None else "") +
                f"#define ENDPIC_SC2_BLANK 0x{BOARD.last('sc2'):04x}\n#define ENDPIC_SC3_BLANK 0x{BOARD.last('sc3'):04x}\n"
                "/* a scene's map (scroll2: 32 x 16 cells of 16 x 16, scroll3: 16 x 8 of 32 x 32): the rectangle of\n"
                " * cells not blank, first row, rows, first column, columns, its first cell in endpic_cells2 / 3\n"
                " * (row-major: code, attribute); the rest blank */\n"
                "extern const unsigned short endpic_rect2[ENDPIC_SCENES][5], endpic_rect3[ENDPIC_SCENES][5];\n"
                "extern const unsigned short endpic_cells2[], endpic_cells3[];\n"
                "extern const unsigned short endpic_palw[];                          /* every scene's palettes */\n"
                "extern const unsigned short endpic_palat[ENDPIC_SCENES][2];         /* scene: scroll2's, scroll3's first word */\n"
                "extern const unsigned short endpic_pals[ENDPIC_SCENES][2];          /* scene: scroll2, scroll3 palette words */\n"
                "#endif\n")
    with open(os.path.join(out, "endpic_assets.c"), "w") as f:
        f.write("/* generated by tools/convert/build_ending_pics.py */\n#include \"endpic_assets.h\"\n")
        f.write("const unsigned char endpic_area[ENDPIC_SCENES] = { " + ", ".join(str(a) for a, _ in scenes) + " };\n")

        def arr(name, vals):
            f.write(f"const unsigned short {name} = {{\n")
            for i in range(0, len(vals), 16):
                f.write("    " + ", ".join(f"0x{v:04x}" for v in vals[i:i + 16]) + ",\n")
            f.write("};\n")
        arr("endpic_rect2[ENDPIC_SCENES][5]", [v for r in rects["sc2"] for v in r])
        arr("endpic_rect3[ENDPIC_SCENES][5]", [v for r in rects["sc3"] for v in r])
        arr("endpic_cells2[]", cells_all["sc2"] or [0])
        arr("endpic_cells3[]", cells_all["sc3"] or [0])
        arr("endpic_palw[]", pal_all or [0])
        arr("endpic_palat[ENDPIC_SCENES][2]", [v for a in pal_at for v in a])
        arr("endpic_pals[ENDPIC_SCENES][2]", [v for s in res for v in (16 * len(s[0][1]), 16 * len(s[1][1]))])
    print(f"ending pictures: scroll2 0x{first['sc2']:04x}-0x{code['sc2'] - 1:04x}, "
          f"scroll3 0x{first['sc3']:04x}-0x{code['sc3'] - 1:04x}")


if __name__ == "__main__":
    main()
