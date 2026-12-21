"""The object panel's portrait (the target: an enemy, an item, a player) and the knock-out icon as
scroll1 cells, in the 2-player and the 3-player HUD.

usage: python3 -I build_hud_faces.py --rom <ff2 rom> [--slots <portrait slots table>] <assets dir>
(the BG3 characters from the ROM's bg3_font, $80:A6E7, the portraits from $7F:D800 (boot block $87:F500),
b_hud_rom.py)

FF2 draws the object panel's portrait on BG3, the HUD's layer, over every other layer: 2 x 2 tiles
($2C18-$2C1B for panel 0, $2C1C-$2C1F for panel 1; FF2 copies the portrait, the graphics at
$7F:D800 + id x 64, into them; palette 3) at FF2 columns 12-13 / 29-30 of rows 1-2, or the
knock-out icon (tiles $0C-$0F, palette 1) there. A CPS-1 sprite there is covered by scroll2's
front pixels wherever the CPS-B priority masks draw them over sprites, so the portrait goes into
scroll1, the HUD's layer, as cells:
  - 3 players (1:1): per portrait id (0-31, 32 the icon) its four 8 x 8 cells, rows 1-2 at a
    panel's columns + 11, + 12.
  - 2 players (widened, screen x shows FF2 pixel 2x / 3, build_hud.py): panel 0's portrait is FF2's
    word pair (12, 13), screen columns 18-20, per id. Panel 1's (FF2 x 232-247) spans screen columns
    43-46: column 43 holds FF2 column 28's last 3 pixels (the bar's end) and the portrait's first 3,
    column 46 the portrait's last 3 and FF2 column 31's first 3 (blank in the template; no HUD routine writes it). Column 43 per id, row
    and class of column 28's word (the words with the same last 3 pixels and palette, from the words
    tools/convert/hud_enum.c pairs with a blank portrait word): a word's pens 1-3 and the portrait's
    5-7 in the combined palette of the word's and palette 3 (build_hud.py's hud_combo); the icon's in
    pens 9-11 of that palette (main.c sets them to FF2 palette 1's colours 1-3, HUDFACE_ICON_PENS); a
    blank word's class takes the portrait alone.
The tiles go into scroll1's extension ranges after the own portraits' (HUDOWN2_SC1_END); a tile an
earlier builder's unit there holds is reused. Writes <assets dir>/hudface_assets.h and gfx.bin.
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

BOARD = board()
CHR_WORD = 0x4000
FACE_PAL, ICON_PAL = 3, 1
ICON = 32


def word_pixels(vram, w):
    rows = decode_tile(vram, CHR_WORD * 2 + (w & 0x3FF) * 16, 2)
    if w & 0x4000:
        rows = [r[::-1] for r in rows]
    if w & 0x8000:
        rows = rows[::-1]
    return rows


def face(vram, wram, pid):
    """portrait id pid (or the icon): 16 rows of 16 colours 0-3, unflipped (FF2's $2C18 words)"""
    if pid < ICON:
        src = wram[0x1D800 + pid * 64:0x1D800 + pid * 64 + 64]
        t4 = [decode_tile(src, k * 16, 2) for k in range(4)]
    else:
        t4 = [decode_tile(vram, CHR_WORD * 2 + (0x0C + k) * 16, 2) for k in range(4)]
    img = [[0] * 16 for _ in range(16)]
    for n, t in enumerate(t4):
        for y in range(8):
            for x in range(8):
                img[(n >> 1) * 8 + y][(n & 1) * 8 + x] = t[y][x]
    return img


def cell(src, c, y0, widened):
    """screen column c of a row: src(FF2 pixel x, y) -> pen (15 transparent); widened: x shows FF2 pixel 2x / 3"""
    return tuple(tuple(src((2 * x) // 3 if widened else x, y) for x in range(8 * c, 8 * c + 8)) for y in range(y0, y0 + 8))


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
    pairs = {(int(l.split()[1], 16), int(l.split()[2], 16)) for l in res.stdout.splitlines() if l.startswith("pair ")}
    left = sorted({a for a, b in pairs if b == 0x2C20})          # FF2 column 28's words (col 29: the blank portrait word)
    tmpl = [int(x, 16) for x in open(os.path.join(out, "hud_template.txt")).read().split()]
    right = [tmpl[r * 32 + 31] for r in (1, 2)]                   # column 31's (no HUD routine writes it)
    if not left or any(word_pixels(vram, w) != word_pixels(vram, 0x0020) for w in right):
        raise SystemExit(f"column 31 holds a non-blank word: {[hex(w) for w in right]}")
    combo = [int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]+", open(os.path.join(out, "hud_assets.c")).read()
                                             .split("hud_combo[24] = {")[1].split("}")[0])]
    first = int(re.search(r"HUDOWN2_SC1_END (0x[0-9a-fA-F]+)",
                          open(os.path.join(out, "hudown2_assets.h")).read()).group(1), 16)
    gfx_path = os.path.join(out, "gfx.bin")
    gfx = BOARD.load_gfx(gfx_path)
    tiles = Sc1Tiles(BOARD, gfx, first)
    faces = [face(vram, wram, pid) for pid in range(ICON + 1)]
    pen = lambda v: 15 if v == 0 else v                           # noqa: E731

    # column 28's words by class: (last 3 pixels, palette); class 0: blank
    classes, word_cls = [None], {}
    for w in left:
        px = tuple(tuple(r[5:8]) for r in word_pixels(vram, w))
        if not any(v for r in px for v in r):
            word_cls[w] = 0
            continue
        key = (px, (w >> 10) & 7)
        if key not in classes:
            classes.append(key)
        word_cls[w] = classes.index(key)
    for _, pal_w in classes[1:]:
        if (pal_w | (FACE_PAL << 4)) not in combo:
            raise SystemExit(f"no combined palette for word palette {pal_w} and portrait palette 3")

    f3, f2a, f2b, f2m = [], [], [], []
    for pid in range(ICON + 1):
        img = faces[pid]
        f3.append([tiles.put(cell(lambda x, y: pen(img[y][x]), c, 8 * h, False), c) for h in range(2) for c in range(2)])
        rows_a, rows_b, rows_m = [], [], []
        for h in range(2):
            # panel 0: FF2 x 96-111 -> screen columns 18-20
            src = lambda x, y: pen(img[y][x - 96]) if 96 <= x < 112 else 15        # noqa: E731
            rows_a.append([tiles.put(cell(src, c, 8 * h, True), c) for c in (18, 19, 20)])
            # panel 1: FF2 x 232-247 -> screen columns 44-46 (46's FF2 column 31 part blank)
            src = lambda x, y: pen(img[y][x - 232]) if 232 <= x < 248 else 15      # noqa: E731
            rows_b.append([tiles.put(cell(src, c, 8 * h, True), c) for c in (44, 45, 46)])
            # panel 1's screen column 43: FF2 column 28's last 3 pixels by class, the portrait's first
            per = []
            for k, cls in enumerate(classes):
                def src(x, y, cls=cls):
                    if x >= 232:
                        v = img[y][x - 232]
                        if v == 0:
                            return 15
                        return v if k == 0 else (8 + v if pid == ICON else 4 + v)
                    v = cls[0][y % 8][x - 229] if cls else 0
                    return 15 if v == 0 else v
                pal = (ICON_PAL if pid == ICON else FACE_PAL) if k == 0 else 8 + combo.index(cls[1] | (FACE_PAL << 4))
                per.append((tiles.put(cell(src, 43, 8 * h, True), 43), pal))
            rows_m.append(per)
        f2a.append(rows_a)
        f2b.append(rows_b)
        f2m.append(rows_m)
    nxt = tiles.write()
    open(gfx_path, "wb").write(gfx)
    combos_used = sorted({8 + combo.index(p | (FACE_PAL << 4)) for _, p in classes[1:]})
    arr = lambda v: "{" + ", ".join(f"0x{x:04x}" for x in v) + "}"  # noqa: E731
    wl = sorted(word_cls)
    with open(os.path.join(out, "hudface_assets.h"), "w") as f:
        f.write("/* generated by tools/convert/build_hud_faces.py */\n#ifndef HUDFACE_ASSETS_H\n#define HUDFACE_ASSETS_H\n"
                f"#define HUDFACE_SC1_FIRST 0x{first:04x}\n#define HUDFACE_SC1_END 0x{nxt:04x}\n"
                f"#define HUDFACE_PAL {FACE_PAL}           /* scroll1 palette of a portrait (FF2 palette 3) */\n"
                f"#define HUDFACE_ICON_PAL {ICON_PAL}      /* of the knock-out icon (id {ICON}; FF2 palette 1) */\n"
                f"#define HUDFACE_ICON {ICON}\n"
                f"#define HUDFACE_CLASSES {len(classes)}\n#define HUDFACE_WORDS {len(wl)}\n"
                "/* the combined scroll1 palettes whose pens 9-11 hold FF2 palette 1's colours 1-3 (the icon in\n"
                " * screen column 43) */\n"
                f"#define HUDFACE_ICON_PENS 9\nstatic const unsigned char hudface_icon_pals[{len(combos_used)}] = "
                "{" + ", ".join(str(p) for p in combos_used) + "};\n"
                "/* 3 players: per id, rows 1-2 x the panel's columns + 11, + 12 */\n"
                f"static const unsigned short hudface3[{ICON + 1}][4] = {{\n")
        for v in f3:
            f.write("  " + arr(v) + ",\n")
        f.write("};\n/* 2 players, panel 0: per id and row 1 / 2, screen columns 18-20 */\n"
                f"static const unsigned short hudface2a[{ICON + 1}][2][3] = {{\n")
        for v in f2a:
            f.write("  {" + ", ".join(arr(r) for r in v) + "},\n")
        f.write("};\n/* panel 1: per id and row, screen columns 44-46 */\n"
                f"static const unsigned short hudface2b[{ICON + 1}][2][3] = {{\n")
        for v in f2b:
            f.write("  {" + ", ".join(arr(r) for r in v) + "},\n")
        f.write("};\n/* panel 1's screen column 43: FF2 column 28's word -> its class (sorted words; a word not\n"
                " * listed: class 0, the portrait alone) */\n"
                f"static const unsigned short hudface_word[HUDFACE_WORDS] = {{\n")
        for i in range(0, len(wl), 10):
            f.write("  " + " ".join(f"0x{w:04x}," for w in wl[i:i + 10]) + "\n")
        f.write("};\nstatic const unsigned char hudface_cls[HUDFACE_WORDS] = {\n")
        for i in range(0, len(wl), 20):
            f.write("  " + " ".join(f"{word_cls[w]}," for w in wl[i:i + 20]) + "\n")
        f.write("};\n/* per id, row and class: the code and scroll1 palette */\n"
                f"static const unsigned short hudface2m[{ICON + 1}][2][HUDFACE_CLASSES][2] = {{\n")
        for v in f2m:
            f.write("  {" + ", ".join("{" + ", ".join(f"{{0x{c:04x}, {p}}}" for c, p in r) + "}" for r in v) + "},\n")
        f.write("};\n#endif\n")
    print(f"target portraits: {ICON + 1} ids, {len(classes)} column 28 classes ({len(wl)} words), "
          f"{tiles.count()} new scroll1 tiles (0x{first:04x}-0x{nxt - 1:04x}), icon pens in palettes {combos_used}")


if __name__ == "__main__":
    main()
