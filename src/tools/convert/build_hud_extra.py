"""The 2-player HUD's pairs that hud_assets.h lacks and every object panel name (1:1), in scroll1 codes of their own.

usage: python3 -I build_hud_extra.py --rom <ff2 rom> [--slots <portrait slots table>] <assets dir>
(the BG3 characters from the ROM's bg3_font, $80:A6E7, b_hud_rom.py)

tools/convert/hud_enum.c lists every pair of words the HUD can show at an even column ("pair") and each name record's
row 3 ("name"); with "x" (this builder's run) also the hazards' and the grenade's names and the pairs holding an
object panel's portrait or knock-out word ("fpair"). build_hud.py makes the tables from its own run (without "x");
this builder, run after the chain's last scroll1 builder, takes whatever the "x" run lists that hud_assets.h does not
hold, so the HUD never falls back to unwidened words
(STATS hud_misses) and the codes the chain gave stay as they were:
  - a pair: its left, middle and right cells widened as build_hud.py widens them (the middle in the pair's palette;
    a pair of two palettes needs a combined palette build_hud.py made already, hud_combo);
  - a "fpair": the portrait's and the icon's cells are hud_faces' (scroll1 cells drawn over the pair, face2_sync),
    so a portrait or icon word is blank here (code BOARD.last("sc1") in its own palette, as the fallback drew it):
    a pair of two such words three blank cells, else the other word's left or right cell and a middle cell of its
    pixels alone, in its palette;
  - every object panel name record (build_hud.py holds none): its cells (player 1's pairs 2-6, player 2's 10-15 of
    row 3) with the name field copied 1:1, not widened (hud_names.py: the 80-pixel field ending at the mapped
    right edge of FF2's column 13 / 30, x 168 / 372), in tiles of its own, each cell in the field's palette.
Tiles go into scroll1's extension ranges after every other builder's (the largest *_SC1_END in the assets dir); a
tile a unit there holds already is reused (Sc1Tiles).
Writes <assets dir>/hud_extra_assets.h (HUD_EXTRA_PAIRS pairs sorted by key, HUD_EXTRA_NAMES records sorted with
their 66 words each, as hud_name_cells) and the tiles into gfx.bin.
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
from cps1_board import Sc1Tiles, board  # noqa: E402
from build_hud import word_pixels, widened  # noqa: E402
from hud_names import OBJ_FIELD, object_name  # noqa: E402

BOARD = board()


def c_array(text, name):
    m = re.search(r"\b" + name + r"\[\d+\] = \{(.*?)\};", text, re.S)
    if not m:
        raise SystemExit(f"hud_assets.c: no {name}")
    return m.group(1)


def face_word(w):
    t = w & 0x3FF
    return (0x18 <= t <= 0x1F) if (w & 0xFC00) == 0x2C00 else ((w & 0xFC00) == 0x2400 and 0x0C <= t <= 0x0F)


def main():
    # the BG3 characters from ff2.sfc (bg3_font, b_hud_rom.py)
    import b_hud_rom
    rom_path, slots, rest = b_hud_rom.rom_args(sys.argv[1:])
    out = rest[0]
    rom = b_hud_rom.fi.load_rom(rom_path)
    vram = b_hud_rom.hud_vram(rom, b_hud_rom.load_slots(slots) if slots else None)
    base = open(os.path.join(out, "hud_assets.c")).read()
    singles = {int(w, 16): (int(l, 16), int(r, 16)) for w, l, r in
               re.findall(r"\{0x([0-9a-f]+), 0x([0-9a-f]+), 0x([0-9a-f]+)\}", c_array(base, "hud_singles"))}
    pairs = {int(k, 16): (int(m, 16), int(p)) for k, _l, m, _r, p in
             re.findall(r"\{0x([0-9a-f]+)UL, 0x([0-9a-f]+), 0x([0-9a-f]+), 0x([0-9a-f]+), (\d+)\}",
                        c_array(base, "hud_pairs"))}
    combo = [int(v, 16) for v in re.findall(r"0x([0-9a-f]+)", c_array(base, "hud_combo"))]
    name_recs = {int(v, 16) for v in re.findall(r"0x([0-9a-f]+)", c_array(base, "hud_name_rec"))}

    tool = os.path.join(ROOT, "out", "harness", "hud_enum")
    os.makedirs(os.path.dirname(tool), exist_ok=True)
    subprocess.run(["gcc", "-std=c99", "-O2", "-o", tool, os.path.join(HERE, "hud_enum.c"),
                    os.path.join(ROOT, "game", "engine", "hud.c")], check=True)
    res = subprocess.run([tool, rom_path, os.path.join(out, "hud_template.txt"), "x"], check=True,
                         capture_output=True, text=True)
    lines = [l.split() for l in res.stdout.splitlines()]
    new = sorted({(int(l[1], 16), int(l[2], 16)) for l in lines if l[0] == "pair"} - {(k >> 16, k & 0xFFFF) for k in pairs})
    fnew = sorted({(int(l[1], 16), int(l[2], 16)) for l in lines if l[0] == "fpair"} - {(k >> 16, k & 0xFFFF) for k in pairs})
    names = {}
    for l in lines:
        if l[0] == "name" and int(l[1], 16) not in name_recs:
            names.setdefault(int(l[1], 16), [None, None])[int(l[2])] = [int(x, 16) for x in l[3:]]

    ends = []
    for f in os.listdir(out):
        if f.endswith(".h") and f != "hud_extra_assets.h":
            ends += [int(v, 16) for v in re.findall(r"#define \w*SC1_(?:HUD_)?END 0x([0-9a-f]+)", open(os.path.join(out, f)).read())]
    first = max(ends)
    gfx_path = os.path.join(out, "gfx.bin")
    gfx = BOARD.load_gfx(gfx_path)
    tiles = Sc1Tiles(BOARD, gfx, first)
    blank_code = BOARD.last("sc1")
    blank = [[0] * 8 for _ in range(8)]

    def tile(rows, col):
        return tiles.put(tuple(tuple(15 if c == 0 else c for _, c in r) for r in rows), col)

    def single(w):
        if w not in singles:
            px = word_pixels(vram, w)
            singles[w] = (tile(widened(px, blank, 0), 0), tile(widened(blank, px, 2), 2))
        return singles[w]

    extra = {}                                    # key -> (left, mid, right, mid palette)
    for a, b in new:
        pa, pb = (a >> 10) & 7, (b >> 10) & 7
        if pa == pb:
            p, shift = pa, 0
        else:
            if (pa | pb << 4) not in combo:
                raise SystemExit(f"pair {a:04x} {b:04x}: palettes {pa}, {pb} have no combined palette in hud_combo")
            p, shift = 8 + combo.index(pa | pb << 4), 4
        mid = widened(word_pixels(vram, a), word_pixels(vram, b), 1)
        mc = tiles.put(tuple(tuple(15 if c == 0 else (c if which == 0 else c + shift) for which, c in r) for r in mid), 1)
        extra[(a << 16) | b] = (single(a)[0], mc, single(b)[1], p)
    for a, b in fnew:
        fa, fb = face_word(a), face_word(b)
        if fa and fb:
            extra[(a << 16) | b] = (blank_code, blank_code, blank_code, 0)
            continue
        w = b if fa else a
        px = word_pixels(vram, w)
        mid = widened(blank, px, 1) if fa else widened(px, blank, 1)
        extra[(a << 16) | b] = (blank_code if fa else single(a)[0], tile(mid, 1), single(b)[1] if fa else blank_code,
                                (w >> 10) & 7)

    def name_cells_of(row, panel):
        """an object panel's name in player 1's (panel 0: pairs 2-6, screen columns 6-20) or player 2's (panel 1:
        pairs 10-15, columns 30-47) cells: its field 1:1 (hud_names.object_name), every cell in the palette of
        the words it shows"""
        k0, k1 = ((2, 7), (10, 16))[panel]
        a, b = OBJ_FIELD[panel]
        for c in range(2 * k0, 2 * k1):
            if not a <= c <= b and any(any(r) for r in word_pixels(vram, row[c])):
                raise SystemExit(f"name row: word {row[c]:04x} at column {c} outside the name field is not blank")
        n = object_name(vram, row, panel)
        field_pal = {(w >> 10) & 7 for w in row[a:b + 1]}
        if len(field_pal) != 1:
            raise SystemExit(f"name field in palettes {sorted(field_pal)}")
        pal = field_pal.pop()
        o = []
        for sc in range(3 * k0, 3 * k1):
            pix = []
            for y in range(8):
                r = []
                for x in range(8 * sc, 8 * sc + 8):
                    p = n.px(x, y)
                    r.append(15 if p is None or p[0] == 0 else p[0])
                pix.append(tuple(r))
            o.append((tiles.put(tuple(pix), sc), pal))
        return o
    recs = sorted(names)
    name_cells = [name_cells_of(names[r][0], 0) + name_cells_of(names[r][1], 1) for r in recs]
    end = tiles.write()
    open(gfx_path, "wb").write(gfx)

    keys = sorted(extra)
    h = ["/* generated by tools/convert/build_hud_extra.py */",
         "#ifndef HUD_EXTRA_ASSETS_H", "#define HUD_EXTRA_ASSETS_H",
         f"#define HUD_EXTRA_SC1_FIRST 0x{first:04x}",
         f"#define HUD_EXTRA_SC1_END 0x{end:04x}",
         "/* the pairs hud_pairs lacks (sorted by key) and the object panel's names hud_name_rec lacks (sorted, 66 words",
         " * each as hud_name_cells) */",
         f"#define HUD_EXTRA_PAIRS {len(keys)}",
         f"#define HUD_EXTRA_NAMES {len(recs)}"]
    if keys:
        h.append("static const HudPair hud_extra_pairs[HUD_EXTRA_PAIRS] = {")
        for i in range(0, len(keys), 4):
            h.append("  " + " ".join(f"{{0x{k:08x}UL, 0x{extra[k][0]:04x}, 0x{extra[k][1]:04x}, 0x{extra[k][2]:04x}, {extra[k][3]}}},"
                                     for k in keys[i:i + 4]))
        h.append("};")
    if recs:
        h.append("static const unsigned short hud_extra_name_rec[HUD_EXTRA_NAMES] = { "
                 + ", ".join(f"0x{r:04x}" for r in recs) + " };")
        h.append("static const unsigned short hud_extra_name_cells[HUD_EXTRA_NAMES * 33 * 2] = {")
        for nc in name_cells:
            vals = [x for c in nc for x in c]
            for i in range(0, len(vals), 12):
                h.append("  " + ", ".join(f"0x{v:04x}" for v in vals[i:i + 12]) + ",")
        h.append("};")
    h.append("#endif")
    open(os.path.join(out, "hud_extra_assets.h"), "w").write("\n".join(h) + "\n")
    print(f"HUD extra: {len(new)} pairs, {len(fnew)} portrait pairs, {len(recs)} names "
          f"({', '.join(f'{r:04x}' for r in recs)}), {tiles.count()} new scroll1 tiles (0x{first:04x}-0x{end:04x})")


if __name__ == "__main__":
    main()
