"""The arcade edition's title screen for CPS-1 (docs/re/title.md, option C), from your
own FF2 ROM.

usage: python3 -I build_title_screen.py --rom <ff2.sfc> <d_title table> <assets dir>

  --rom                   the frames from the ROM (tools/rombuild/d_screens.py and its table
                          tools/rombuild/recorded/d_title.tsv: the steady frame 7200, and per script
                          frame FINAL FIGHT's x and the screens its flame and colours come from); the
                          stage-name font is ff2_image.card_picture

Run after build_select.py: the tiles go after the select screen's sprites, the
stage's scroll3 tiles and the 3-player HUD's scroll1 codes and palettes.

The logo is FF2's, widened 1.5 times and centred (FF2's sits 12 pixels left of the
middle once widened): FINAL FIGHT (BG1) on scroll3, sliding in from the left with
FF2's bounce (BG1's x every script frame); the metal 2 (BG2) as sprites in
a palette of its own, which takes BG2's colours frame by frame (the fade-in under
the flames, the crossfade, the glint: FF2's palette sets $27-$34); the flame 2 as
sprites, FF2's cels (shapes) in FF2's colours frame by frame, drawn opaque where
FF2 adds them to the screen: over black that is the same, and where FF2's add
whitens them over the metal 2 their colours take the 2's mean colour added (the
2 under them at its fade-in level). ARCADE EDITION in FF2's stage-name font in the logo's fire colours (two
palettes: top halves, bottom halves), FF2's TM, and the copyright sign and comma
of FF2's ASCII font for the copyright line (the shell's text font).

Writes the tiles into <assets dir>/gfx.bin and title2_assets.h / .c: the intro's
script, one entry per FF2 frame from the screen's set-up (6612).
"""
import os
import re
import sys
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mock_title as mt  # noqa: E402
from cps1_gfx import best_palette, cps_colour, encode_16, encode_32, encode_8_pair, optimize_palettes  # noqa: E402
from snes_ppu import decode_tile, oam_entries, palette  # noqa: E402
from cps1_board import board  # noqa: E402

BOARD = board()   # the graphics layout (cps1_board.py, CPS1_BOARD)
SPR_LAST, SC3_LAST, SC1_LAST = BOARD.last("spr"), BOARD.last("sc3") - 1, BOARD.last("sc1") - 1   # blanks kept
T0, T1 = 6612, 7074           # the script: the screen's set-up to the text (FF2 frames of the first run)
STEADY = 7200
LOGO_DX = 12                  # the widened logo + TM centred
SUB_Y = 144                   # ARCADE EDITION's lines 144-159
FLAME_BOX = (150, 24, 224, 144)


def q4(c):
    return tuple((x >> 4) * 17 for x in c)


# dump and slide_start read a Mesen recording of the title: tools/rombuild/d_recorded.py writes and checks
# d_title.tsv's script (tparam / tstep) with them
def dump(cap, f):
    p = os.path.join(cap, "video", f"f{f:06d}")
    if not os.path.exists(p + ".vram"):
        return None
    return tuple(open(p + e, "rb").read() for e in (".vram", ".cgram", ".oam"))


def slide_start(R):
    return min(f for f, r in R.items() if int(r["bg1_hs"]) < 256 and f > 6630)


def flame_pens(oam, vram, r):
    """the flame 2's pens in FLAME_BOX: {(x, y): (pen, palette)}"""
    out = {}
    x0, y0, x1, y1 = FLAME_BOX
    for e in reversed(oam_entries(oam, int(r["objmode"]))):
        for ty in range(e["h"] // 8):
            for tx in range(e["w"] // 8):
                t = e["tile"]
                n = (t & 0x100) | ((((t >> 4) + ty) & 0x0F) << 4) | (((t & 0x0F) + tx) & 0x0F)
                word = int(r["objbase"]) + (n & 0xFF) * 16 + (int(r["objoff"]) if n & 0x100 else 0)
                rows = decode_tile(vram, word * 2, 4)
                dx = (e["w"] // 8 - 1 - tx) if e["hf"] else tx
                dy = (e["h"] // 8 - 1 - ty) if e["vf"] else ty
                for yy in range(8):
                    for xx in range(8):
                        c = rows[7 - yy if e["vf"] else yy][7 - xx if e["hf"] else xx]
                        X, Y = e["x"] + dx * 8 + xx, (e["y"] + dy * 8 + yy + 1) & 0xFF
                        if c and x0 <= X < x1 and y0 <= Y < y1:
                            out[(X, Y)] = (c, e["pal"])
    return out


def widen_px(px, x0):
    """{(x, y): v} -> CPS-1 columns, FF2 column x0 at CPS-1 column 0 (x0 even)"""
    cols = {}
    for (x, y), v in px.items():
        cols.setdefault(x, {})[y] = v
    hi = max(cols) + 1
    out = {}
    for X in range((hi - x0) * 3 // 2 + 2):
        for y, v in cols.get(x0 + (2 * X) // 3, {}).items():
            out[(X, y)] = v
    return out


def asset_val(out, header, macro):
    return int(re.search(macro + r" (0x[0-9a-fA-F]+|\d+)", open(os.path.join(out, header)).read()).group(1), 0)


def rom_plan(rom, table):
    """the script frames from the table: [(frame, BG1 x, (vram, cgram, oam, regs) or None)], the per-frame
    run's offset, the slide's first frame"""
    par = dict(table.rows["tparam"])
    plan = []
    for f, hs, so, sc in table.rows["tstep"]:
        if so == "-":
            plan.append((f, hs, None))
            continue
        vram_f, _, oam_f, r = table.dump(rom, so)
        plan.append((f, hs, (vram_f, table.dump(rom, sc)[1], oam_f, r)))
    return plan, par["offset"], par["slide"]


def main():
    if len(sys.argv) != 5 or sys.argv[1] != "--rom":
        raise SystemExit(__doc__)
    sys.path.insert(0, os.path.join(HERE, "..", "rombuild"))
    import d_screens as ds
    import ff2_image as fi
    rom = fi.load_rom(sys.argv[2])
    table = ds.Table(sys.argv[3])
    cap = ds.Source(rom, table, "logo")
    out = sys.argv[4]
    report = []
    gfx = BOARD.load_gfx(os.path.join(out, "gfx.bin"))
    spr_next = spr_first = asset_val(out, "select_assets.h", "SELECT_SPR_END")
    rep = open(os.path.join(out, "report.txt")).read()
    sc3_next = sc3_first = BOARD.first("sc3") + int(re.search(r"scroll3 (\d+) of", rep).group(1))
    sc1_next = sc1_first = asset_val(out, "hud3_assets.h", "HUD3_SC1_END")
    sc1_pal0 = asset_val(out, "hud3_assets.h", "HUD3_SC1_PALS")
    spr_seen = {}

    def spr_code(pens):
        nonlocal spr_next
        data = bytes(encode_16(pens))
        if data not in spr_seen:
            if spr_next > SPR_LAST:
                raise SystemExit("sprite region full")
            BOARD.put(gfx, "spr", spr_next, data)
            spr_seen[data] = spr_next
            spr_next += 1
        return spr_seen[data]

    sc1_seen = {}

    def sc1_code(pens):
        nonlocal sc1_next
        data = bytes(encode_8_pair(pens, pens))
        if data not in sc1_seen:
            if sc1_next > SC1_LAST:
                raise SystemExit("scroll1 region full")
            BOARD.put(gfx, "sc1", sc1_next, data)
            sc1_seen[data] = sc1_next
            sc1_next += 1
        return sc1_seen[data]

    plan, offset, die = rom_plan(rom, table)
    report.append(f"the per-frame run is {offset} frames after the first (the slide's first frame)")

    # ---- the steady logo ----
    (bg1, bg2, bg3), vram, cgram = mt.layers(cap, STEADY)
    p1, p2 = bg1.load(), bg2.load()
    # FINAL FIGHT: scroll3, widened (screen x = CPS-1 column of FF2 x 0, + LOGO_DX)
    ff = {(x, y): q4(p1[x, y][:3]) for y in range(224) for x in range(256) if p1[x, y][3]}
    wff = widen_px(ff, 0)
    ys = [y for x, y in wff]
    fy0 = min(ys) // 32 * 32
    cols = sorted(set(wff.values()))
    if len(cols) > 15:
        raise SystemExit("FINAL FIGHT's colours do not fit one palette")
    ff_blocks = []
    xs = [x for x, y in wff]
    bx0, bx1 = min(xs) // 32, max(xs) // 32
    by1 = max(ys) // 32
    ff_codes = []
    sc3_seen = {}
    for by in range(fy0 // 32, by1 + 1):
        row = []
        for bx in range(bx0, bx1 + 1):
            pens = [[15] * 32 for _ in range(32)]
            any_px = False
            for y in range(32):
                for x in range(32):
                    c = wff.get((bx * 32 + x, by * 32 + y))
                    if c is not None:
                        pens[y][x] = cols.index(c)
                        any_px = True
            if not any_px:
                row.append(BOARD.blank["sc3"])
                continue
            data = bytes(encode_32(pens))
            if data not in sc3_seen:
                if sc3_next > SC3_LAST:
                    raise SystemExit("scroll3 region full")
                BOARD.put(gfx, "sc3", sc3_next, data)
                sc3_seen[data] = sc3_next
                sc3_next += 1
            row.append(sc3_seen[data])
        ff_codes.append(row)
    ff_pal = [cps_colour(c) for c in cols] + [0] * (16 - len(cols))
    report.append(f"FINAL FIGHT: scroll3 {len(sc3_seen)} tiles ({len(ff_codes[0])} x {len(ff_codes)} blocks), 1 palette")

    # the metal 2: sprites in BG2's palette (pens kept, the palette follows FF2 frame by frame)
    vr = vram
    two = {}
    two_pal_no = None
    for y in range(224):
        for x in range(256):
            if p2[x, y][3]:
                two[(x, y)] = p2[x, y][:3]
    pal_all = palette(cgram)
    # BG2's pens: find each pixel's index in its BG palette (BG2 uses one palette)
    cand = None
    for pn in range(8):
        cs = pal_all[pn * 16:pn * 16 + 16]
        if all(c in cs[1:] for c in two.values()):
            cand = pn
            break
    if cand is None:
        raise SystemExit("the metal 2's colours are not one BG palette")
    two_pal_no = cand
    two_pens = {p: pal_all[cand * 16:cand * 16 + 16].index(c, 1) for p, c in two.items()}
    wtwo = widen_px(two_pens, 0)
    txs = [x for x, y in wtwo]
    tys = [y for x, y in wtwo]
    tx0, ty0 = min(txs), min(tys)
    two_pieces = []
    for by in range(ty0, max(tys) + 1, 16):
        for bx in range(tx0, max(txs) + 1, 16):
            pens = [[15] * 16 for _ in range(16)]
            n = 0
            for y in range(16):
                for x in range(16):
                    c = wtwo.get((bx + x, by + y))
                    if c:
                        pens[y][x] = c - 1
                        n += 1
            if n:
                two_pieces.append((bx, by, spr_code(pens)))
    report.append(f"the metal 2: {len(two_pieces)} sprite pieces (BG palette {two_pal_no})")

    # ---- the flame 2's cels (shape: pens) and the per-frame script ----
    cels, cel_pieces = [], []
    script = []                                 # per FF2 frame: (cel or 255, flame palette, 2's palette, FINAL FIGHT x)
    pals_flame, pals_two = [], []

    def pal_index(lst, p):
        if p not in lst:
            lst.append(p)
        return lst.index(p)
    steady_two = [cps_colour(q4(c)) for c in pal_all[cand * 16 + 1:cand * 16 + 16]] + [0]
    last = None
    for f, hs, src in plan:
        if src is None:
            script.append(last[:3] + (hs,))
            continue
        vram_f, cg_f, oam_f, r = src
        fp = flame_pens(oam_f, vram_f, r)
        cg = palette(cg_f)
        two_p = [cps_colour(q4(c)) for c in cg[cand * 16 + 1:cand * 16 + 16]] + [0]
        if not fp:
            cel = 255
            fpal = [0] * 16
        else:
            shape = tuple(sorted((p, c) for p, (c, pal) in fp.items()))
            if shape not in cels:
                cels.append(shape)
            cel = cels.index(shape)
            pal = Counter(pal for c, pal in fp.values()).most_common(1)[0][0]
            fpal = [cps_colour(q4(c)) for c in cg[128 + pal * 16 + 1:128 + pal * 16 + 16]] + [0]
        entry = (cel, pal_index(pals_flame, fpal), pal_index(pals_two, two_p), hs)
        script.append(entry)
        last = entry
    # the flames over the metal 2 (FF2 adds them to the screen): while they burn their colours
    # take the 2's mean colour added (clamped), the 2 drawn under them at its level; from the
    # crossfade (the slide's first frame) the dying flames go behind the 2 (outside it they are
    # FF2's colours over black) and the 2 takes the flames' light over it added, averaged over the 2's pixels
    behind = [0] * len(script)
    for i, (cel, fpi, tpi, hs) in enumerate(script):
        if cel == 255:
            continue
        if T0 + i >= die:
            over = [c for (x, y), c in cels[cel] if (x, y) in two]
            fw = pals_flame[fpi]
            mean = [sum((fw[c - 1] >> sh) & 15 for c in over) / len(two) for sh in (8, 4, 0)]
            tw = pals_two[tpi]
            tint = [0xF000 | (min(15, round(((w >> 8) & 15) + mean[0])) << 8) |
                    (min(15, round(((w >> 4) & 15) + mean[1])) << 4) | min(15, round((w & 15) + mean[2]))
                    if j < 15 else 0 for j, w in enumerate(tw)]
            script[i] = (cel, fpi, pal_index(pals_two, tint), hs)
            behind[i] = 1
            continue
        tw = [w for w in pals_two[tpi][:15]]
        add = [sum((w >> s) & 15 for w in tw) / 15 for s in (8, 4, 0)]
        if max(add) < 0.5:
            continue
        base = pals_flame[fpi]
        wh = [0xF000 | (min(15, round(((w >> 8) & 15) + add[0])) << 8) | (min(15, round(((w >> 4) & 15) + add[1])) << 4) |
              min(15, round((w & 15) + add[2])) if j < 15 else 0 for j, w in enumerate(base)]
        script[i] = (cel, pal_index(pals_flame, wh), tpi, hs)
    # the sprite list a step goes out with is shown one frame after its palettes and scroll (MAME
    # copies the list at the vblank's start, before the CPU's vblank writes the new list's base), so
    # each step carries the next FF2 frame's cel and order: the cels and the palettes change on
    # FF2's frames together
    script = [(script[i + 1][0] if i + 1 < len(script) else e[0],) + e[1:] for i, e in enumerate(script)]
    behind = [behind[i + 1] if i + 1 < len(behind) else b for i, b in enumerate(behind)]
    for shape in cels:
        px = {p: c for p, c in shape}
        w = widen_px({(x, y): c for (x, y), c in px.items()}, 0)
        pieces = []
        xs = [x for x, y in w]
        ys = [y for x, y in w]
        for by in range(min(ys), max(ys) + 1, 16):
            for bx in range(min(xs), max(xs) + 1, 16):
                pens = [[15] * 16 for _ in range(16)]
                n = 0
                for y in range(16):
                    for x in range(16):
                        c = w.get((bx + x, by + y))
                        if c:
                            pens[y][x] = c - 1
                            n += 1
                if n:
                    pieces.append((bx, by, spr_code(pens)))
        cel_pieces.append(pieces)
    report.append(f"flame 2: {len(cels)} cels, {sum(len(p) for p in cel_pieces)} pieces; {len(pals_flame)} flame palettes, "
                  f"{len(pals_two)} palettes of the 2 over the script ({len(script)} frames)")

    # ---- text ----
    cardv, cardc = ds.card_font_vram(rom), bytes(512)        # (the font's pens only: no colours read)
    tall = mt.Font(cardv, 0x4000, cardc, 1, True)
    pix1 = [q4(c[:3]) for c in mt.widen(bg1).getdata() if c[3]]

    def lum(c):
        return 0.3 * c[0] + 0.59 * c[1] + 0.11 * c[2]
    fire = sorted({c for c in pix1 if c[0] > 150 and c[0] > c[2] + 60}, key=lambda c: -lum(c))
    fire_hi, fire_mid, fire_lo = fire[len(fire) // 6], fire[len(fire) // 2], fire[(5 * len(fire)) // 6]
    blue = min({c for c in pix1 if c[2] > 120 and c[2] > c[0] + 60}, key=lum)
    text = "ARCADE EDITION"
    letters = sorted(set(text) - {" "})
    ae_code = {}
    for ch in letters:
        g = tall.pens(ch)
        top = [[15 if c == 0 else c for c in row] for row in g[:8]]
        bot = [[15 if c == 0 else c for c in row] for row in g[8:]]
        ae_code[ch] = (sc1_code(top), sc1_code(bot))
    ae_pals = [[0, cps_colour(blue), cps_colour(fire_lo), cps_colour(fire_hi)] + [0] * 12,
               [0, cps_colour(blue), cps_colour(fire_lo), cps_colour(fire_mid)] + [0] * 12]
    # FF2's ASCII font (BG3, palette 2): the copyright sign ('#') and the comma, the TM
    menu_font = mt.Font(vram, 0x4000, cgram, 2, False)

    def ascii_pens(ch):
        return [[15 if c == 0 else c for c in row] for row in menu_font.pens(ch)]
    copy_code, comma_code = sc1_code(ascii_pens("#")), sc1_code(ascii_pens(","))
    q = mt.layer_params if hasattr(mt, "layer_params") else None
    r = mt.regs_row(cap, STEADY)
    tm_words = []
    for c in (26, 27):
        tx, ty = c, 15
        a = ((int(r["bg3_map"]) + ty * 32 + tx) * 2) & 0xFFFF
        tm_words.append(vram[a] | (vram[a + 1] << 8))
    tm_code = []
    tm_pal = (tm_words[0] >> 10) & 7
    for w in tm_words:
        rows = decode_tile(vram, (0x4000 * 2 + (w & 0x3FF) * 16) & 0xFFFF, 2)
        tm_code.append(sc1_code([[15 if c == 0 else c for c in row] for row in rows]))
    if tm_pal != 2:
        report.append(f"note: the TM is in BG3 palette {tm_pal}, drawn in the text palette")
    bb = mt.widen(mt.over(mt.over(mt.Image.new("RGBA", (256, 224), (0, 0, 0, 0)), bg2), bg1)).getbbox()
    right = int(bb[2]) + 8 + LOGO_DX
    ae_x = right - 8 * len(text)
    tm_x = int(bb[2]) - 4 + LOGO_DX
    open(os.path.join(out, "gfx.bin"), "wb").write(gfx)

    # ---- write ----
    H = ["/* Generated by tools/convert/build_title_screen.py from your own FF2 captures. */",
         "#ifndef TITLE2_ASSETS_H", "#define TITLE2_ASSETS_H",
         "typedef struct { short dx, dy; unsigned short code; } TitlePiece;",
         f"#define TITLE2_X {LOGO_DX}           /* screen x of FF2's x 0, widened (the logo centred) */",
         f"#define TITLE2_FF_BX {bx0}           /* FINAL FIGHT: scroll3 blocks from (bx, by) */",
         f"#define TITLE2_FF_BY {fy0 // 32}",
         f"#define TITLE2_FF_W {len(ff_codes[0])}",
         f"#define TITLE2_FF_H {len(ff_codes)}",
         "extern const unsigned short title2_ff_code[TITLE2_FF_H][TITLE2_FF_W];",
         "extern const unsigned short title2_ff_pal[16];",
         f"#define TITLE2_TWO_PIECES {len(two_pieces)}",
         "extern const TitlePiece title2_two[TITLE2_TWO_PIECES];   /* the metal 2 (screen pixels at x 0) */",
         f"#define TITLE2_CELS {len(cel_pieces)}",
         "extern const unsigned short title2_cel_first[TITLE2_CELS + 1];",
         f"extern const TitlePiece title2_cel_piece[{sum(len(p) for p in cel_pieces)}];   /* the flame 2's cels */",
         f"#define TITLE2_FLAME_PALS {len(pals_flame)}",
         "extern const unsigned short title2_flame_pal[TITLE2_FLAME_PALS][16];",
         f"#define TITLE2_TWO_PALS {len(pals_two)}",
         "extern const unsigned short title2_two_pal[TITLE2_TWO_PALS][16];",
         f"#define TITLE2_SCRIPT {len(script)}       /* FF2 frames {T0}-{T1 - 1}: the set-up, flame, slide, glint */",
         "typedef struct { unsigned char cel, flame_pal, two_pal, behind; unsigned short ff_x; } TitleStep;   /* cel 255: none; behind: the flame behind the 2; ff_x: FF2's BG1 x */",
         "extern const TitleStep title2_script[TITLE2_SCRIPT];",
         f"#define TITLE2_STEADY_TWO_PAL {pal_index(pals_two, steady_two)}",
         f'#define TITLE2_AE_TEXT "{text}"',
         f'#define TITLE2_AE_LETTERS "{"".join(letters)}"',
         "extern const unsigned short title2_ae_code[" + str(2 * len(letters)) + "];   /* top, bottom per letter */",
         f"#define TITLE2_AE_X {ae_x}", f"#define TITLE2_AE_Y {SUB_Y}",
         f"#define TITLE2_AE_PAL {sc1_pal0}        /* scroll1 palettes: ARCADE EDITION top, bottom halves */",
         "extern const unsigned short title2_ae_pal[32];",
         f"#define TITLE2_COPY_CODE 0x{copy_code:04x}   /* FF2's copyright sign ('#') and comma, scroll1 palette 2 */",
         f"#define TITLE2_COMMA_CODE 0x{comma_code:04x}",
         f"#define TITLE2_TM_CODE0 0x{tm_code[0]:04x}", f"#define TITLE2_TM_CODE1 0x{tm_code[1]:04x}",
         f"#define TITLE2_TM_X {tm_x}", "#define TITLE2_TM_Y 128",
         f"#define TITLE2_SPR_END 0x{spr_next:04x}", f"#define TITLE2_SC3_END 0x{sc3_next:04x}",
         f"#define TITLE2_SC1_END 0x{sc1_next:04x}", f"#define TITLE2_SC1_PAL_END {sc1_pal0 + 2}",
         "#endif"]
    C = ['/* Generated by tools/convert/build_title_screen.py from your own FF2 captures. */', '#include "title2_assets.h"']
    C.append("const unsigned short title2_ff_code[TITLE2_FF_H][TITLE2_FF_W] = {" +
             ", ".join("{" + ", ".join(f"0x{c:04x}" for c in row) + "}" for row in ff_codes) + "};")
    C.append("const unsigned short title2_ff_pal[16] = {" + ", ".join(f"0x{w:04x}" for w in ff_pal) + "};")
    C.append("const TitlePiece title2_two[TITLE2_TWO_PIECES] = {" + ", ".join(f"{{ {x}, {y}, 0x{c:04x} }}" for x, y, c in two_pieces) + "};")
    firsts, allp = [], []
    for p in cel_pieces:
        firsts.append(len(allp))
        allp += p
    firsts.append(len(allp))
    C.append("const unsigned short title2_cel_first[TITLE2_CELS + 1] = {" + ", ".join(str(v) for v in firsts) + "};")
    C.append(f"const TitlePiece title2_cel_piece[{len(allp)}] = {{")
    for i in range(0, len(allp), 6):
        C.append("    " + ", ".join(f"{{ {x}, {y}, 0x{c:04x} }}" for x, y, c in allp[i:i + 6]) + ",")
    C.append("};")
    for name, lst in (("title2_flame_pal", pals_flame), ("title2_two_pal", pals_two)):
        C.append(f"const unsigned short {name}[{len(lst)}][16] = {{")
        for p in lst:
            C.append("    {" + ", ".join(f"0x{w:04x}" for w in p) + "},")
        C.append("};")
    C.append("const TitleStep title2_script[TITLE2_SCRIPT] = {")
    for i in range(0, len(script), 6):
        C.append("    " + ", ".join(f"{{ {a}, {b}, {c}, {behind[i + k]}, {d} }}" for k, (a, b, c, d) in enumerate(script[i:i + 6])) + ",")
    C.append("};")
    C.append("const unsigned short title2_ae_code[" + str(2 * len(letters)) + "] = {" +
             ", ".join(f"0x{ae_code[ch][k]:04x}" for ch in letters for k in (0, 1)) + "};")
    C.append("const unsigned short title2_ae_pal[32] = {" + ", ".join(f"0x{w:04x}" for p in ae_pals for w in p) + "};")
    open(os.path.join(out, "title2_assets.h"), "w").write("\n".join(H) + "\n")
    open(os.path.join(out, "title2_assets.c"), "w").write("\n".join(C) + "\n")
    report.append(f"sprite codes 0x{spr_first:04x}-0x{spr_next - 1:04x} ({spr_next - spr_first}), scroll3 0x{sc3_first:04x}-"
                  f"0x{sc3_next - 1:04x} ({sc3_next - sc3_first}), scroll1 0x{sc1_first:04x}-0x{sc1_next - 1:04x} "
                  f"({sc1_next - sc1_first}), scroll1 palettes {sc1_pal0}-{sc1_pal0 + 1}")
    open(os.path.join(out, "title2.log"), "w").write("\n".join(report) + "\n")
    print("\n".join(report))


if __name__ == "__main__":
    main()
