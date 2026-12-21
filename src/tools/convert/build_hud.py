"""FF2's HUD for the CPS-1 text layer (scroll1), widened to the arcade aspect.

usage: python3 -I build_hud.py --rom <ff2 rom> [--slots <portrait slots table>] <assets dir>
(the BG3 characters, HUD palettes and portraits from the ROM, b_hud_rom.py; the portrait slots as
tools/rombuild/recorded/b_hud_slots.tsv records them)

The HUD's tile pixels from the HUD layer BG3's characters (2bpp, VRAM word
$4000, as b_hud_rom.hud_vram builds them); its template (the 4 x 32 tilemap words the HUD
starts from) from the ROM's HUD routines (hud_template.c). The HUD is drawn 1.5 times as wide, like the
rest of the game: each pair of FF2 HUD columns (2k, 2k + 1; 16 pixels) becomes
three 8-pixel scroll1 columns (24 pixels; screen column X shows FF2 pixel
2X / 3). The first shows only FF2 column 2k, the third only 2k + 1, the
middle one both, so the tiles come from:
  - every FF2 HUD word (tile, palette, flips): a left tile and a right tile;
  - every pair of words the HUD can show at an even column (listed by
    tools/convert/hud_enum.c, which runs game/engine/hud.c over every bar,
    score, lives and clock value): a middle tile and its palette.
Palettes: scroll1 0-7 are FF2's HUD palettes (colours 1-3 -> pens 1-3); a
middle tile whose two words have different palettes gets a combined palette
(first word pens 1-3, second word pens 5-7) from 8 on. SNES colour 0 -> pen 15
(transparent). Each 64-byte scroll1 unit holds the tile in both halves.

The object panel's portraits ($82:CD8E: 2 x 2 BG3 tiles, graphics $7F:D800 +
id x 64, palette 3; and the knock-out icon, tiles $0C-$0F, palette 1) become
sprites, 24 x 16 widened (two 16 x 16 tiles each), so they sit where FF2
puts them whatever the column's parity: ids 0-31 from $7F:D800 as the boot
unpacks it (b_hud_rom.boot_wram),
sprite palettes 30 (BG3 palette 3) and 31 (BG3 palette 1), tiles after the
sprite frames (report.txt's count). FF2 bar colours change palette colour 2
at run time, so the combined palettes are listed (hud_combo).
The object panel's names are not here: build_hud_extra.py copies every name
record 1:1 (hud_names.py); hud_name_rec holds one record 0, which never
matches.

Writes the tiles into <assets dir>/gfx.bin (scroll1 from SC1_HUD) and
hud_assets.h / hud_assets.c: palettes, FF2's HUD template (4 x 32 words) and
the lookup tables (sorted, for a binary search on the 68000).
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
from cps1_gfx import cps_colour, encode_8_pair  # noqa: E402
from snes_ppu import decode_tile, palette  # noqa: E402
from cps1_board import board  # noqa: E402

BOARD = board()   # the graphics layout (cps1_board.py, CPS1_BOARD)
SC1_HUD = BOARD.first("sc1") + 1   # first scroll1 code used (the first is the solid black tile)
SC1_LAST = BOARD.last("sc1")
CHR_WORD = 0x4000   # BG3 characters (VRAM word)


def word_pixels(vram, w):
    """8x8 colour indices (0-3) of an FF2 HUD tilemap word, flips applied."""
    rows = decode_tile(vram, CHR_WORD * 2 + (w & 0x3FF) * 16, 2)
    if w & 0x4000:
        rows = [r[::-1] for r in rows]
    if w & 0x8000:
        rows = rows[::-1]
    return rows


def widened(left_rows, right_rows, part):
    """Columns 8 * part .. + 7 of the 24-pixel widening of two 8-pixel tiles.
    Pixels are (which tile, colour)."""
    src = [[(0, c) for c in left_rows[y]] + [(1, c) for c in right_rows[y]] for y in range(8)]
    return [[src[y][(2 * X) // 3] for X in range(8 * part, 8 * part + 8)] for y in range(8)]


def main():
    # BG3 characters, HUD palettes and portraits from ff2.sfc (b_hud_rom.py), the portrait slots from the
    # recorded table
    import b_hud_rom
    rom_path, slots, rest = b_hud_rom.rom_args(sys.argv[1:])
    out = rest[0]
    rom = b_hud_rom.fi.load_rom(rom_path)
    vram = b_hud_rom.hud_vram(rom, b_hud_rom.load_slots(slots or b_hud_rom.DEFAULT_SLOTS))
    pal = palette(b_hud_rom.hud_cgram(rom))
    wram = b_hud_rom.boot_wram(rom)
    # FF2's HUD template: the ROM's HUD routines (game/engine/hud.c and hud_template.c's ports) over a
    # recorded stage 1 moment
    tdir = os.path.join(ROOT, "out", "harness")
    os.makedirs(tdir, exist_ok=True)
    ttool = os.path.join(tdir, "hud_template")
    subprocess.run(["gcc", "-std=c99", "-O2", "-o", ttool, os.path.join(HERE, "hud_template.c"),
                    os.path.join(ROOT, "game", "engine", "hud.c")], check=True)
    tmpl = [int(w, 16) for w in subprocess.run([ttool, rom_path], check=True, capture_output=True,
                                               text=True).stdout.split()]
    if len(tmpl) != 128:
        raise SystemExit("hud_template: not 128 words")

    # the pairs the HUD can show (hud_enum runs the C HUD code)
    tool = os.path.join(tdir, "hud_enum")
    subprocess.run(["gcc", "-std=c99", "-O2", "-o", tool, os.path.join(HERE, "hud_enum.c"),
                    os.path.join(ROOT, "game", "engine", "hud.c")], check=True)
    tfile = os.path.join(out, "hud_template.txt")
    open(tfile, "w").write(" ".join(f"{w:04x}" for w in tmpl))
    res = subprocess.run([tool, rom_path, tfile], check=True, capture_output=True, text=True)
    lines = [l.split() for l in res.stdout.splitlines()]
    pairs = sorted({(int(l[1], 16), int(l[2], 16)) for l in lines if l[0] == "pair"})
    words = sorted({a for a, _ in pairs} | {b for _, b in pairs})

    gfx_path = os.path.join(out, "gfx.bin")
    gfx = BOARD.load_gfx(gfx_path)
    tiles, code = {}, SC1_HUD

    def put(pix):
        nonlocal code
        key = tuple(tuple(r) for r in pix)
        if key not in tiles:
            if code > SC1_LAST:
                raise SystemExit("scroll1 region full")
            BOARD.put(gfx, "sc1", code, encode_8_pair(pix, pix))
            tiles[key] = code
            code += 1
        return tiles[key]

    blank = [[0] * 8 for _ in range(8)]
    singles = []
    for w in words:
        px = word_pixels(vram, w)
        lt = put([[15 if c == 0 else c for _, c in r] for r in widened(px, blank, 0)])
        rt = put([[15 if c == 0 else c for _, c in r] for r in widened(blank, px, 2)])
        singles.append((w, lt, rt))
    combos = []
    mids = []
    for a, b in pairs:
        pa, pb = (a >> 10) & 7, (b >> 10) & 7
        if pa == pb:
            p, shift = pa, 0
        else:
            if (pa, pb) not in combos:
                combos.append((pa, pb))
            p, shift = 8 + combos.index((pa, pb)), 4
        mid = widened(word_pixels(vram, a), word_pixels(vram, b), 1)
        pix = [[15 if c == 0 else (c if which == 0 else c + shift) for which, c in r] for r in mid]
        mids.append(((a << 16) | b, put(pix), p))
    lr = {w: (l, r) for w, l, r in singles}
    mid_of = {k: (c, p) for k, c, p in mids}

    # the object panel's names are build_hud_extra.py's (copied 1:1, hud_names.py): one record 0 here, which
    # never matches (the game looks a panel's name up only when it is not 0)
    name_recs = [0x0000]
    name_cells = [[(BOARD.last("sc1"), 0)] * 33]
    if 8 + len(combos) > 32:
        raise SystemExit("too many palette combinations")
    # the portraits as sprites
    import re
    from cps1_gfx import encode_16
    rep = open(os.path.join(out, "report.txt")).read()
    spr0 = int(re.search(r"sprite tiles: (\d+) of", rep).group(1))

    def sprite_pair(tiles2x2):
        """four 8x8 colour-index tiles (TL, TR, BL, BR) -> two 16x16 sprite tiles, widened"""
        img = [[0] * 16 for _ in range(16)]
        for n, t in enumerate(tiles2x2):
            for y in range(8):
                for x in range(8):
                    img[(n >> 1) * 8 + y][(n & 1) * 8 + x] = t[y][x]
        wide = [[img[y][(2 * X) // 3] for X in range(24)] for y in range(16)]
        a = [[15 if c == 0 else c for c in r[:16]] for r in wide]
        b = [[15 if c == 0 else c for c in r[16:]] + [15] * 8 for r in wide]
        return encode_16(a), encode_16(b)

    pcode = spr0
    for pid in range(33):
        if pid < 32:
            src = wram[0x1D800 + pid * 64:0x1D800 + pid * 64 + 64]
            t4 = [decode_tile(src, k * 16, 2) for k in range(4)]
        else:
            t4 = [decode_tile(vram, CHR_WORD * 2 + (0x0C + k) * 16, 2) for k in range(4)]
        a, b = sprite_pair(t4)
        BOARD.put(gfx, "spr", pcode, a)
        BOARD.put(gfx, "spr", pcode + 1, b)
        pcode += 2
    if pcode > BOARD.last("spr") + 1:
        raise SystemExit("sprite region full")
    open(gfx_path, "wb").write(gfx)
    obj_pal = []
    for q in (3, 1):
        cols = [0] * 16
        for c in range(1, 4):
            cols[c] = cps_colour(pal[q * 4 + c])
        obj_pal += cols

    words_pal = []
    for n in range(32):
        cols = [0] * 16
        if n < 8:
            for c in range(1, 4):
                cols[c] = cps_colour(pal[n * 4 + c])
        elif n - 8 < len(combos):
            pa, pb = combos[n - 8]
            for c in range(1, 4):
                cols[c] = cps_colour(pal[pa * 4 + c])
                cols[c + 4] = cps_colour(pal[pb * 4 + c])
        words_pal += cols

    def c_array(ctype, name, vals, fmt):
        lines = [f"const {ctype} {name}[{len(vals)}] = {{"]
        for i in range(0, len(vals), 8):
            lines.append("  " + ", ".join(fmt(v) for v in vals[i:i + 8]) + ",")
        return "\n".join(lines + ["};"])

    open(os.path.join(out, "hud_assets.h"), "w").write(
        "/* Generated by tools/convert/build_hud.py from your own FF2 dump. */\n"
        "#ifndef HUD_ASSETS_H\n#define HUD_ASSETS_H\n"
        "typedef struct { unsigned short word, left, right; } HudSingle;   /* FF2 word -> scroll1 codes */\n"
        "typedef struct { unsigned long key; unsigned short left, mid, right, pal; } HudPair; /* word << 16 | word; the three codes */\n"
        "extern const unsigned short palette_sc1[512];\n"
        "extern const unsigned short hud_template[128];   /* FF2 HUD rows 0-3, FF2 tilemap words */\n"
        f"#define HUD_SINGLES {len(singles)}\n#define HUD_PAIRS {len(mids)}\n"
        f"#define SC1_HUD_END 0x{code:04x}   /* first scroll1 code after the HUD's */\n"
        f"#define SC1_HUD_PALS {8 + len(combos)}   /* scroll1 palettes the HUD uses */\n"
        "extern const unsigned char hud_combo[24];       /* scroll1 palette 8 + n: FF2 palettes a | b << 4 (pens 1-3, 5-7) */\n"
        f"#define HUD_PORTRAIT_CODE 0x{spr0:04x}   /* sprite tiles: portrait id k at + 2k (left 16, right 8 pixels); id 32: the knock-out icon */\n"
        "#define HUD_PORTRAIT_PAL 30           /* sprite palettes 30 (portraits) and 31 (icon) */\n"
        "extern const unsigned short hud_obj_pal[32];\n"
        f"#define HUD_NAMES {len(name_recs)}\n"
        "extern const unsigned short hud_name_rec[HUD_NAMES];   /* one record 0, never matched: the names are hud_extra_assets.h's */\n"
        "extern const unsigned short hud_name_cells[HUD_NAMES * 33 * 2];   /* scroll1 row 7: P1 columns 14-28, P2 38-55 (code, palette) */\n"
        "extern const HudSingle hud_singles[HUD_SINGLES];\n"
        "extern const HudPair hud_pairs[HUD_PAIRS];\n"
        "#endif\n")
    open(os.path.join(out, "hud_assets.c"), "w").write(
        '#include "hud_assets.h"\n'
        + c_array("unsigned short", "palette_sc1", words_pal, lambda v: f"0x{v:04x}") + "\n"
        + c_array("unsigned short", "hud_template", tmpl, lambda v: f"0x{v:04x}") + "\n"
        + c_array("HudSingle", "hud_singles", singles, lambda s: f"{{0x{s[0]:04x}, 0x{s[1]:04x}, 0x{s[2]:04x}}}") + "\n"
        + c_array("HudPair", "hud_pairs", mids,
                  lambda m: f"{{0x{m[0]:08x}UL, 0x{lr[m[0] >> 16][0]:04x}, 0x{m[1]:04x}, 0x{lr[m[0] & 0xFFFF][1]:04x}, {m[2]}}}") + "\n"
        + c_array("unsigned char", "hud_combo", [a | (b << 4) for a, b in combos] + [0] * (24 - len(combos)), lambda v: f"0x{v:02x}") + "\n"
        + c_array("unsigned short", "hud_obj_pal", obj_pal, lambda v: f"0x{v:04x}") + "\n"
        + c_array("unsigned short", "hud_name_rec", name_recs, lambda v: f"0x{v:04x}") + "\n"
        + c_array("unsigned short", "hud_name_cells", [x for nc in name_cells for c in nc for x in c], lambda v: f"0x{v:04x}") + "\n")
    print(f"HUD widened: {len(words)} words, {len(pairs)} pairs, {code - SC1_HUD} scroll1 tiles "
          f"(0x{SC1_HUD:04x}-0x{code - 1:04x}), {8 + len(combos)} palettes")


if __name__ == "__main__":
    main()
