"""FF2's stage title card (stage 1) for the CPS-1 text layer (scroll1), widened to the arcade aspect.

usage: python3 -I build_title.py --rom <ff2 rom> <assets dir>

FF2 draws the card on BG3 (2bpp characters at word $4000, map at word $4C00):
the stage's map picture in BG3 rows 23-31 and the typed name in rows 21-22
(text $82:E8DA[stage x 4], at VRAM $82:E8DC[stage x 4]; a letter is tile
char + $60 over char + $A0, palette 1). An HDMA table at $D74C sets BG3's
vertical scroll for screen lines 16-91 one line at a time; the title card's
steps rewrite it: the picture drops in as a
stretched line, is revealed upwards with its top line stretched above it,
scrolls away, then the HUD slides in. Every screen row of 8 lines in that
band is a "pattern": which picture line each of its lines shows. This
script runs the same table writes for the whole card, collects every
pattern, and draws each one widened (screen pixel X shows FF2 pixel 2X / 3)
as scroll1 tiles. It also draws the name with 0-17 letters typed.

The VRAM image (the picture up, the name typed) and the flag's three blink
states ($82:C759: count 0-4 normal, 5-6 A, 7-10 B) come from ff2.sfc
(c_cards_rom.card_vram / card_cgram: the card's jobs, its map rows, the name
as $82:C525 types it, the palette states $7F:B540 / $B580 / $B5C0 and the
name's palette $82:E94C).

Writes tiles into <assets dir>/gfx.bin (cps1_board.Sc1Tiles: from scroll1's first extension code, one
tile a unit; on a one-bank board from SC1_HUD_END of hud_assets.h, two a unit) and title_assets.h / title_assets.c: the patterns (sorted keys, tile rows), the
name rows by letters typed, and the card's palettes in the three blink states
(scroll1 palettes from SC1_HUD_PALS on).
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from cps1_gfx import cps_colour  # noqa: E402
from snes_ppu import decode_tile, palette  # noqa: E402
from cps1_board import Sc1Tiles, board  # noqa: E402

CHR_WORD, MAP_WORD = 0x4000, 0x4C00
BOARD = board()   # the graphics layout (cps1_board.py, CPS1_BOARD)
SC1_LAST = BOARD.last("sc1") - 1   # the last code stays the blank (transparent) tile
MAP_ROW, MAP_LINES = 23, 72
STAGE = 0                  # stage 1's text index ($84:C128 & $1F)


def lorom(bank, addr):
    return (bank & 0x7F) * 0x8000 + (addr - 0x8000)


def bg3_rows(vram, row0, nrows):
    """(palette, colour) or None per pixel of BG3 tilemap rows row0.. (256 wide)."""
    img = [[None] * 256 for _ in range(nrows * 8)]
    for r in range(nrows):
        for c in range(32):
            a = ((MAP_WORD + ((row0 + r) & 31) * 32 + c) * 2) & 0xFFFF
            w = vram[a] | (vram[a + 1] << 8)
            t = decode_tile(vram, (CHR_WORD * 2 + (w & 0x3FF) * 16) & 0xFFFF, 2)
            if w & 0x4000:
                t = [x[::-1] for x in t]
            if w & 0x8000:
                t = t[::-1]
            p = (w >> 10) & 7
            for y in range(8):
                for x in range(8):
                    if t[y][x]:
                        img[r * 8 + y][c * 8 + x] = (p, t[y][x])
    return img


def widen(img):
    return [[row[(2 * X) // 3] for X in range(384)] for row in img]


# ---- the HDMA table: the title card's writes ----

def title_frames():
    """The BG3 scroll value of lines 16-91 after each frame of the card, from
    the HDMA init ($82:C81D) through the step that turns it off, as (state id
    of the step that wrote it, or -1, table). The state id is what the
    sandbox (main.c, title_frame) looks the frame up by."""
    v = [0x2F] * 76
    out = [(-1, list(v))]
    step, n = 0, 0
    while step != 0x16:
        sid = state_id(step, n)
        if step == 0x00:                                 # $82:C36F
            n = 0; step = 2
        elif step == 0x02:                               # $82:C380
            a = 0xE8 - n
            for j in range(4):
                v[n + j] = (a - j) & 0xFFFF
            n += 4
            if n >= 0x48:
                step = 4
        elif step in (0x04, 0x06):                       # $82:C3B9, $82:C3C6
            if step == 4:
                n = 0; step = 6
            a = 0xE8 - n
            for k in range(0x4A - n):
                v[k] = (a - k) & 0xFFFF
            n += 1
            if n >= 0x42:
                for k in range(8):
                    v[k] = 0x2F
                step = 8
        elif step in (0x08, 0x0A):                       # the blink: the table stays
            step = 0x0C
            continue
        elif step == 0x0C:
            n = 0; step = 0x0E
        elif step == 0x0E:                               # $82:C44B
            n += 4
            if n >= 0x4A:
                step = 0x10
                k = 0
            else:
                for k in range(0x4A - n):
                    v[k] = (n + 0x9F) & 0xFFFF
                k = 0x4A - n
            for j in range(4):
                v[k + j] = 0x2F
        elif step == 0x10:
            step = 0x12
        elif step in (0x12, 0x14):                       # $82:C498, $82:C4AD
            if step == 0x12:
                n = 0; step = 0x14
            n += 4
            if n >= 0x40:
                step = 0x16
            for k in range(n):
                v[k] = (0x2F - n) & 0xFFFF
        if sid >= 0:
            out.append((sid, list(v)))
    return out


def state_id(step, n):
    """The frames whose step writes the table, by the step and sweep word before
    them (main.c's title_state): 2 n / 4, 6 18 + n (step 4: as 6 with n 0),
    E 84 + n / 4, 14 103 + n / 4 (step 12: as 14 with n 0); -1 otherwise."""
    if step == 0x02:
        return n >> 2
    if step == 0x04:
        return 18
    if step == 0x06:
        return 18 + n
    if step == 0x0E:
        return 84 + (n >> 2)
    if step == 0x12:
        return 103
    if step == 0x14:
        return 103 + (n >> 2)
    return -1


STATES = 119


def row_lines(v, row):
    """Screen row `row` (lines 8 row .. + 7): each line's picture line (0-71) or -1."""
    lines = []
    for y in range(row * 8, row * 8 + 8):
        bg = ((y + v[y - 16] + 1) & 0xFF) if 16 <= y < 92 else (-1 if y < 16 else (y - 16) & 0xFF)
        lines.append(bg - 0xB8 if bg >= 0xB8 else -1)
    return lines


def key_of(lines):
    h = 0
    for l in lines:
        h = ((h << 3) & 0xFFFFFFFF) ^ (l + 1)
    return h


def rom_inputs(rom_path):
    """The VRAM image and the three blink states' CGRAM of stage 1's card (area 0), from ff2.sfc."""
    import c_cards_rom as cr
    r = cr.load_rom(rom_path)
    vram = cr.card_vram(r, 0, "stage card, stage 1 (licence at $4800)")
    return vram, [cr.card_cgram(r, 0, state) for state in (0, 1, 2)]


def main():
    if len(sys.argv) < 4 or sys.argv[1] != "--rom":
        raise SystemExit("usage: build_title.py --rom <ff2 rom> <assets dir>")
    rom_path, out = sys.argv[2:4]
    vram, cgs = rom_inputs(rom_path)
    rom = open(rom_path, "rb").read()
    hud_h = open(os.path.join(out, "hud_assets.h")).read()
    first = BOARD.sc1_ext()[0][0] if BOARD.sc1_ext() else int(re.search(r"SC1_HUD_END (0x[0-9a-f]+)", hud_h).group(1), 16)
    pal0 = int(re.search(r"SC1_HUD_PALS (\d+)", hud_h).group(1))

    pic = widen(bg3_rows(vram, MAP_ROW, MAP_LINES // 8))
    o = lorom(0x82, 0xE8DA + STAGE * 4)
    tptr, tvram = rom[o] | (rom[o + 1] << 8), rom[o + 2] | (rom[o + 3] << 8)
    text = rom[lorom(0x82, tptr) + 1:lorom(0x82, tptr) + 1 + rom[lorom(0x82, tptr)]]
    trow, tcol = (tvram - MAP_WORD) >> 5, tvram & 31
    name_full = bg3_rows(vram, trow, 2)

    # the patterns the card shows (screen rows 2-11: lines 16-95)
    frames = title_frames()
    pats = {}
    for _, v in frames:
        for row in range(2, 12):
            l = row_lines(v, row)
            if any(x >= 0 for x in l):
                pats[key_of(l)] = l
    keys = sorted(pats)
    seen = {}
    for _, v in frames:
        for row in range(2, 12):
            l = row_lines(v, row)
            assert seen.setdefault(key_of(l), tuple(l)) == tuple(l), "key collision"
    assert 0 not in pats

    # the map's columns in screen columns
    cols = [X for X in range(48) if any(pic[y][X * 8 + i] for y in range(MAP_LINES) for i in range(8))]
    c0, c1 = cols[0], cols[-1] + 1

    gfx_path = os.path.join(out, "gfx.bin")
    gfx = BOARD.load_gfx(gfx_path)
    tiles = Sc1Tiles(BOARD, gfx, first, SC1_LAST)
    pals = []                                     # each: list of CGRAM indices (pens 0-14)

    def pal_for(idxs):
        for n, p in enumerate(pals):
            if idxs <= set(p):
                return n
        for n, p in enumerate(pals):
            if len(set(p) | idxs) <= 15:
                p.extend(sorted(idxs - set(p)))
                return n
        pals.append(sorted(idxs))
        return len(pals) - 1

    def put(px, col):
        """px: 8 rows of 8 CGRAM indices or None, for scroll1 column `col` -> (code, palette)
        (cps1_board.Sc1Tiles: a unit's halves)"""
        idxs = {c for r in px for c in r if c is not None}
        if not idxs:
            return (BOARD.blank["sc1"], 0)
        n = pal_for(idxs)
        pix = tuple(tuple(15 if c is None else pals[n].index(c) for c in r) for r in px)
        return (tiles.put(pix, col, n), pal0 + n)

    def cg(pc):
        return None if pc is None else pc[0] * 4 + pc[1]

    rows = []
    for k in keys:
        l = pats[k]
        r = []
        for X in range(c0, c1):
            r.append(put([[cg(pic[y][X * 8 + i]) if y >= 0 else None for i in range(8)] for y in l], 8 + X))
        rows.append(r)

    # the name, 0..len letters typed
    tx0, tx1 = (tcol * 8 * 3) // 2 // 8, ((tcol + len(text)) * 8 * 3 + 15) // 2 // 8
    names = []
    for n in range(len(text) + 1):
        img = [[name_full[y][x] if tcol * 8 <= x < (tcol + n) * 8 else None for x in range(256)] for y in range(16)]
        w = widen(img)
        names.append([[put([[cg(w[r * 8 + y][X * 8 + i]) for i in range(8)] for y in range(8)], 8 + X)
                       for X in range(tx0, tx1)] for r in range(2)])
    code = tiles.write()
    open(gfx_path, "wb").write(gfx)
    if pal0 + len(pals) > 32:
        raise SystemExit("too many scroll1 palettes")

    pal_words = []
    for cgram in cgs:
        cp = palette(cgram)
        for p in pals:
            pal_words += [cps_colour(cp[i]) for i in p] + [0] * (16 - len(p))

    def arr(ctype, name, vals, per=8, fmt=lambda v: f"0x{v:04x}"):
        lines = [f"const {ctype} {name}[{len(vals)}] = {{"]
        for i in range(0, len(vals), per):
            lines.append("  " + ", ".join(fmt(v) for v in vals[i:i + per]) + ",")
        return "\n".join(lines + ["};"])

    states = [[0] * 11 for _ in range(STATES)]       # 10 rows: pattern + 1; then the HUD rows cut off
    got = set()
    for sid, v in frames:
        if sid < 0:
            continue
        assert sid not in got and sid < STATES
        got.add(sid)
        for row in range(2, 12):
            l = row_lines(v, row)
            states[sid][row - 2] = keys.index(key_of(l)) + 1 if any(x >= 0 for x in l) else 0
        top = (17 + v[0]) & 0xFF
        states[sid][10] = (top + 7) >> 3 if top < 32 else 4
    assert len(got) == STATES
    flat_rows = [w for r in rows for c in r for w in c]
    flat_names = [w for n in names for r in n for c in r for w in c]
    ncols = c1 - c0
    open(os.path.join(out, "title_assets.h"), "w").write(
        "/* Generated by tools/convert/build_title.py from your own FF2 dumps. */\n"
        "#ifndef TITLE_ASSETS_H\n#define TITLE_ASSETS_H\n"
        f"#define TITLE_STAGE {STAGE}          /* the stage text index ($84:C128 & $1F) the card is drawn for */\n"
        f"#define TITLE_PATTERNS {len(keys)}\n"
        f"#define TITLE_COL0 {8 + c0}          /* scroll1 column of a pattern's first tile */\n"
        f"#define TITLE_COLS {ncols}\n"
        "extern const unsigned long title_keys[TITLE_PATTERNS];   /* sorted: key of the 8 picture lines (key_of) */\n"
        "extern const unsigned short title_rows[TITLE_PATTERNS * TITLE_COLS * 2];   /* code, palette */\n"
        f"#define TITLE_STATES {STATES}\n"
        "extern const unsigned char title_states[TITLE_STATES * 11];   /* per state: screen rows 2-11 (pattern + 1), HUD rows cut */\n"
        f"#define TITLE_TEXT_LEN {len(text)}\n"
        f"#define TITLE_TEXT_ROW {trow + 4}      /* scroll1 rows of the name (two) */\n"
        f"#define TITLE_TEXT_COL0 {8 + tx0}\n#define TITLE_TEXT_COLS {tx1 - tx0}\n"
        "extern const unsigned short title_text[(TITLE_TEXT_LEN + 1) * 2 * TITLE_TEXT_COLS * 2];\n"
        f"#define TITLE_PAL0 {pal0}\n#define TITLE_PALS {len(pals)}\n"
        f"#define TITLE_SC1_END 0x{code:04x}   /* the next free scroll1 code after the card's */\n"
        "extern const unsigned short title_pal[3 * TITLE_PALS * 16];   /* normal, blink A, blink B */\n"
        "#endif\n")
    open(os.path.join(out, "title_assets.c"), "w").write(
        '#include "title_assets.h"\n'
        + arr("unsigned long", "title_keys", keys, 6, lambda v: f"0x{v:08x}UL") + "\n"
        + arr("unsigned short", "title_rows", flat_rows, 12) + "\n"
        + arr("unsigned char", "title_states", [x for st in states for x in st], 11, lambda v: str(v)) + "\n"
        + arr("unsigned short", "title_text", flat_names, 12) + "\n"
        + arr("unsigned short", "title_pal", pal_words, 8) + "\n")
    print(f"title card: {len(frames)} table states, {len(keys)} patterns x {ncols} columns, "
          f"name {len(text)} letters x {tx1 - tx0} columns, {tiles.count()} scroll1 units "
          f"(0x{first:04x}-0x{code - 1:04x}), {len(pals)} palettes from {pal0}")


if __name__ == "__main__":
    main()
