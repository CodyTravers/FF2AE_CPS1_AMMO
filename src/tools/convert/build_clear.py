"""FF2's stage-clear effect (stage 1's end) for the CPS-1 text layer (scroll1), widened.

usage: python3 -I build_clear.py --rom <ff2 rom> <assets dir>

$82:C5D4 with the stage-end flag starts the HDMA table at $D74C (BG3's
vertical scroll for screen lines 16-93, as for the title card) and $82:C604
steps it by $D744: step 2 ($82:C62C, $D745 += 4 to $40) scrolls the HUD up
behind line 16; step 4 loads the map picture and its palettes; step 6
($82:C6A7, += 4 to $4A) drops the stage's map picture (BG3 rows 23-31) in
from the top; step 8 writes "ROUND 1 CLEAR" into BG3 rows 10-11, which the
table's last entry (BG3 scroll -17 from line 92 on) shows on screen lines
96-111; step A blinks the flag's palette ($82:C759: count 5-6 and 7-10 of
every 11, ten rounds), and the text's colour turns red / cream every 16
frames ($ADC8 - 1, bit 4). The frames are keyed by the step and sweep word
after the frame ($82:C5D4 and the first step run in the same frame). Every
8-line screen row of lines 16-95 is a pattern (which picture lines it shows,
of the picture without or with the text) drawn widened (screen pixel X shows
FF2 pixel 2X / 3) as scroll1 tiles after the title card's; the HUD rows cut
off follow BG3's scroll of line 16, as for the title card.

The table states come from c_cards_rom.clear_calls (a port of $82:C604's
writes, call by call), the picture and the text from c_cards_rom.clear_vram
and the six palette states (flag state x text colour) from
c_cards_rom.clear_cgram (area 2: stage 1's clear), all from ff2.sfc.
capture_inputs reads the same inputs from a Mesen presentation capture
(pres/pres.tsv, video/f*.vram / .cgram) for tools/rombuild/c_check_cards.py.

Writes tiles into <assets dir>/gfx.bin and clear_assets.h / clear_assets.c:
the frames' keys and row states, the patterns' tile rows, and the palettes in
the three blink states (scroll1 palettes after the title card's).
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from build_title import BOARD, MAP_ROW, MAP_LINES, SC1_LAST, bg3_rows, key_of, row_lines, widen  # noqa: E402
from cps1_gfx import cps_colour  # noqa: E402
from cps1_board import Sc1Tiles  # noqa: E402
from snes_ppu import palette  # noqa: E402

TEXT_ROW = 10                                  # BG3 rows of "ROUND 1 CLEAR"
PIC_PLAIN, PIC_TEXT = 109390, 109420        # capture_inputs' VRAM frames: the map picture (step 6), with the text (step A)


def read_pres(path):
    rows = {}
    for line in open(path).read().splitlines()[1:]:
        f = line.split("\t")
        rows[int(f[0])] = f
    return rows


def table_values(hexrow):
    """BG3 vertical scroll of lines 16-91 from the HDMA table (count, word entries;
    the first covers lines 0-15)."""
    t, out, i = bytes.fromhex(hexrow), [], 0
    while i + 2 < len(t) and t[i]:
        out.append(t[i + 1] | (t[i + 2] << 8))
        i += 3
    return out[1:77]


CLEAR_AREA = 2                                 # stage 1's last area


def capture_inputs(cap):
    """From a presentation capture: the frames' (step, word, table) in order (None where the clear's table is
    not on), the VRAM of the picture frames (PIC_PLAIN, PIC_TEXT) and of the text frame, the CGRAM of the six
    blink states and a description of where they came from."""
    pres = read_pres(os.path.join(cap, "pres", "pres.tsv"))
    vid = os.path.join(cap, "video")
    calls = []
    for fr in sorted(pres):
        if not (int(pres[fr][7], 16) & 4) or int(pres[fr][8]) > 0x0A:
            calls.append(None)
            continue
        calls.append((int(pres[fr][8]), int(pres[fr][9]), table_values(pres[fr][15])))
    vrams = [open(os.path.join(vid, f"f{f:06d}.vram"), "rb").read() for f in (PIC_PLAIN, PIC_TEXT)]
    cg_frames = {}
    for fr in sorted(pres):                      # a CGRAM dump in each state: flag (count) x text (tick)
        path = os.path.join(vid, f"f{fr:06d}.cgram")
        if int(pres[fr][8]) != 0x0A or not os.path.exists(path):
            continue
        cnt, tick = int(pres[fr][9]) & 0xFF, int(pres[fr][6])
        state = (2 if cnt >= 7 else 1 if cnt >= 5 else 0) + 3 * (((tick - 1) >> 4) & 1)
        cg_frames.setdefault(state, fr)
    if len(cg_frames) != 6:
        raise SystemExit(f"blink states in the capture: {sorted(cg_frames)}")
    cgs = [open(os.path.join(vid, f"f{cg_frames[k]:06d}.cgram"), "rb").read() for k in range(6)]
    return calls, vrams, vrams[1], cgs, f"CGRAM of frames {[cg_frames[k] for k in range(6)]}"


def rom_inputs(rom_path):
    """The same from ff2.sfc (c_cards_rom): $82:C604's calls, the clear's VRAM at step $0A (the picture and
    the text), the six blink states' CGRAM (flag state k % 3, text colour k // 3)."""
    import c_cards_rom as cr
    r = cr.load_rom(rom_path)
    vram = cr.clear_vram(r, CLEAR_AREA)
    cgs = [cr.clear_cgram(r, CLEAR_AREA, k % 3, k // 3) for k in range(6)]
    return cr.clear_calls(), [vram, vram], vram, cgs, "ff2.sfc (c_cards_rom)"


def main():
    if len(sys.argv) < 4 or sys.argv[1] != "--rom":
        raise SystemExit("usage: build_clear.py --rom <ff2 rom> <assets dir>")
    out = sys.argv[3]
    calls, vrams, vt, cgs, source = rom_inputs(sys.argv[2])
    title_h = open(os.path.join(out, "title_assets.h")).read()
    pal0 = int(re.search(r"TITLE_PAL0 (\d+)", title_h).group(1)) + int(re.search(r"TITLE_PALS (\d+)", title_h).group(1))
    first = int(re.search(r"TITLE_SC1_END (0x[0-9a-f]+)", title_h).group(1), 16)

    pics = [widen(bg3_rows(v, MAP_ROW, MAP_LINES // 8)) for v in vrams]
    # the frames of the clear whose table changed: key (step << 8 | sweep word after the frame)
    frames, prev = [], None
    for call in calls:
        if call is None:
            prev = None
            continue
        step, word, v = call
        if v != prev or step >= 8:
            frames.append(((step << 8) | (word & 0xFF if step < 8 else 0), 1 if step >= 8 else 0, v))
        prev = v
    states, seen = {}, {}
    for key, pic, v in frames:
        states.setdefault(key, (pic, v))
    pats = {}
    for pic, v in states.values():
        for row in range(2, 12):
            l = row_lines(v, row)
            if any(x >= 0 for x in l):
                pats[(pic, key_of(l))] = (pic, l)
    pkeys = sorted(pats)
    cols = [X for X in range(48) if any(pics[1][y][X * 8 + i] for y in range(MAP_LINES) for i in range(8))]
    c0, c1 = cols[0], cols[-1] + 1

    gfx_path = os.path.join(out, "gfx.bin")
    gfx = BOARD.load_gfx(gfx_path)
    tiles, pals = Sc1Tiles(BOARD, gfx, first, SC1_LAST), []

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
        """8 rows of 8 CGRAM indices (None: transparent) for scroll1 column col -> (code, palette)
        (cps1_board.Sc1Tiles)"""
        idxs = {c for r in px for c in r if c is not None}
        if not idxs:
            return (BOARD.blank["sc1"], 0)
        n = pal_for(idxs)
        pix = tuple(tuple(15 if c is None else pals[n].index(c) for c in r) for r in px)
        return (tiles.put(pix, col, n), pal0 + n)

    def cg(pc):
        return None if pc is None else pc[0] * 4 + pc[1]

    rows = []
    for pk in pkeys:
        pic, l = pats[pk]
        rows.append([put([[cg(pics[pic][y][X * 8 + i]) if y >= 0 else None for i in range(8)] for y in l], 8 + X)
                     for X in range(c0, c1)])
    # the text: BG3 rows 10-11 on screen lines 96-111 (scroll1 rows 14-15), widened
    tw = widen(bg3_rows(vt, TEXT_ROW, 2))
    tcols = [X for X in range(48) if any(tw[y][X * 8 + i] for y in range(16) for i in range(8))]
    t0, t1 = tcols[0], tcols[-1] + 1
    text = [[put([[cg(tw[r * 8 + y][X * 8 + i]) for i in range(8)] for y in range(8)], 8 + X) for X in range(t0, t1)]
            for r in range(2)]
    end = tiles.write()
    open(gfx_path, "wb").write(gfx)
    if pal0 + len(pals) > 32:
        raise SystemExit("too many scroll1 palettes")
    pal_words = []
    for k in range(6):
        cp = palette(cgs[k])
        for p in pals:
            pal_words += [cps_colour(cp[i]) for i in p] + [0] * (16 - len(p))

    keys = sorted(states)
    st = []
    for k in keys:
        pic, v = states[k]
        r = []
        for row in range(2, 12):
            l = row_lines(v, row)
            r.append(pkeys.index((pic, key_of(l))) + 1 if any(x >= 0 for x in l) else 0)
        top = (17 + v[0]) & 0xFF
        r.append((top + 7) >> 3 if top < 32 else 4)
        st += r

    def arr(ctype, name, vals, per=8, fmt=lambda v: f"0x{v:04x}"):
        lines = [f"const {ctype} {name}[{len(vals)}] = {{"]
        for i in range(0, len(vals), per):
            lines.append("  " + ", ".join(fmt(v) for v in vals[i:i + per]) + ",")
        return "\n".join(lines + ["};"])

    open(os.path.join(out, "clear_assets.h"), "w").write(
        "/* Generated by tools/convert/build_clear.py from your own FF2 capture. */\n"
        "#ifndef CLEAR_ASSETS_H\n#define CLEAR_ASSETS_H\n"
        f"#define CLEAR_KEYS {len(keys)}\n"
        "extern const unsigned short clear_keys[CLEAR_KEYS];   /* sorted: $D744 << 8 | $D745 after the frame (step >= 8: 0) */\n"
        "extern const unsigned char clear_states[CLEAR_KEYS * 11];   /* per key: screen rows 2-11 (pattern + 1), HUD rows cut */\n"
        f"#define CLEAR_PATTERNS {len(pkeys)}\n"
        f"#define CLEAR_COL0 {8 + c0}\n#define CLEAR_COLS {c1 - c0}\n"
        "extern const unsigned short clear_rows[CLEAR_PATTERNS * CLEAR_COLS * 2];   /* code, palette */\n"
        f"#define CLEAR_TEXT_ROW {TEXT_ROW + 4}      /* scroll1 rows of the text (two: screen lines 96-111) */\n"
        f"#define CLEAR_TEXT_COL0 {8 + t0}\n#define CLEAR_TEXT_COLS {t1 - t0}\n"
        "extern const unsigned short clear_text[2 * CLEAR_TEXT_COLS * 2];   /* code, palette */\n"
        f"#define CLEAR_PAL0 {pal0}\n#define CLEAR_PALS {len(pals)}\n"
        f"#define CLEAR_SC1_END 0x{end:04x}   /* the next free scroll1 code after the clear's */\n"
        "extern const unsigned short clear_pal[6 * CLEAR_PALS * 16];   /* flag normal, A, B; text red, then cream */\n"
        "#endif\n")
    open(os.path.join(out, "clear_assets.c"), "w").write(
        '#include "clear_assets.h"\n'
        + arr("unsigned short", "clear_keys", keys, 8) + "\n"
        + arr("unsigned char", "clear_states", st, 11, lambda v: str(v)) + "\n"
        + arr("unsigned short", "clear_rows", [w for r in rows for c in r for w in c], 12) + "\n"
        + arr("unsigned short", "clear_text", [w for r in text for c in r for w in c], 12) + "\n"
        + arr("unsigned short", "clear_pal", pal_words, 8) + "\n")
    print(f"stage clear: {len(keys)} table states, {len(pkeys)} patterns x {c1 - c0} columns, "
          f"{tiles.count()} scroll1 units (0x{first:04x}-0x{end - 1:04x}), "
          f"{len(pals)} palettes from {pal0}; blink states from {source}")


if __name__ == "__main__":
    main()
