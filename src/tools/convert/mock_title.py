"""Mock-ups of a "Final Fight 2 AE" title screen for CPS-1, from FF2's own title art.

usage: python3 -I mock_title.py <title capture dir> <title card dump prefix> <out dir> [<capture dir>...]

  <title capture dir>   captures/title_ff2.sh output covering FF2's title (out/ff2_title/logo:
                        regs.tsv, shots/, video/fNNNNNN.*), frames 6400 on; frames before 6400 for
                        ff2_title.png are read from its sibling "overview" (the power-on run)
  <title card dump>     a dump with the stage title card up (out/pres/boot1/video/f01236): its BG3
                        holds FF2's 8 x 16 stage-name font (letter c: tile c + $60 over c + $A0)
  <out dir>             out/compare
  <capture dir>...      captures dumped every frame over part of the flame (out/ff2_title/menu:
                        6936-7720), used where they have the frame

Reads only the captures; writes pictures and a cost report, never the sandbox's assets.

FF2's title (docs/re/title.md): BG1 "Final Fight" (4bpp, map word $5000), BG2 the metal "2"
($5800), BG3 the text in FF2's ASCII font (2bpp, map $4C00, chr $4000, palette 2), the flame "2"
as sprites added to the screen by colour math. The steady frame (STEADY) is drawn from its dump
and checked against the screenshot. Everything is widened the project's way (screen pixel X
shows FF2 pixel 2X / 3); text is drawn unwidened in 8-pixel cells, as the shell's text is.

Writes:
  ff2_title.png        FF2's title sequence over time, at 4:3 (frames from power-on, no input)
  title_mockups.png    the options, attract (INSERT COIN) and credited (PUSH START, CREDIT 2), at 4:3
  title_mockups/       each mock-up at 384 x 224
  title_costs.txt      tiles and palettes per part and option (the project's conversion:
                       colours to CPS-1's 4 bits, blocks of more than 15 colours reduced,
                       palettes packed by cps1_gfx.optimize_palettes, identical tiles shared)
"""
import csv
import os
import sys
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from cps1_gfx import best_palette, optimize_palettes, reduce_colours  # noqa: E402
from snes_ppu import decode_tile, oam_entries, palette, render_bg, window  # noqa: E402
from PIL import Image, ImageDraw  # noqa: E402

STEADY = 7200                 # the title with its menu, steady (dumped every 8 frames from 6400)
FLAME = (6628, 7000)          # the flame "2" (sprites): from the spark to the end of the crossfade
FLAME_BOX = (150, 24, 224, 144)
SEQ = [(6630, "6630 spark (OBJ, colour add)"), (6700, "6700 the flame 2 grows"),
       (6800, "6800 burning 2 (10-frame cels)"), (6940, "6940 flames whiten"),
       (6962, "6962 metal 2 shows (palette steps)"), (6972, "6972 FINAL FIGHT slides in (BG1 x)"),
       (6990, "6990 bounce 4 px, settles 6995"), (7040, "7040 the 2's glint (palette cycle)"),
       (7080, "7073 TM, menu, copyright: steady"), (9900, "9777 after a demo: score table"),
       (300, "213 Licensed by Nintendo (power-on)"), (500, "368 CAPCOM (each loop)")]
W43, H43 = 597, 448            # 4:3 at twice the lines


def q4(c):
    return tuple((x >> 4) * 17 for x in c)


def widen(img):
    """FF2 256-wide RGBA -> 384 wide (X shows 2X / 3)."""
    w, h = img.size
    out = Image.new(img.mode, (w * 3 // 2, h))
    src, dst = img.load(), out.load()
    for y in range(h):
        for X in range(w * 3 // 2):
            dst[X, y] = src[(2 * X) // 3, y]
    return out


_regs = {}


def regs_row(cap, f):
    if hasattr(cap, "regs"):                # a stand-in built from the ROM (tools/rombuild/d_screens.Source)
        return cap.regs(f)
    if cap not in _regs:
        _regs[cap] = {int(r["frame"]): r for r in csv.DictReader(open(os.path.join(cap, "regs.tsv")), delimiter="\t")}
    if f not in _regs[cap]:
        raise SystemExit(f"no regs row for frame {f}")
    return _regs[cap][f]


def layers(cap, f):
    """(BG1, BG2, BG3) of frame f as 256 x 224 RGBA windows, and the dump's CGRAM / VRAM."""
    if hasattr(cap, "dump"):                # a stand-in built from the ROM (tools/rombuild/d_screens.Source)
        vram, cg, _, r = cap.dump(f)
    else:
        p = os.path.join(cap, "video", f"f{f:06d}")
        vram, cg = open(p + ".vram", "rb").read(), open(p + ".cgram", "rb").read()
        r = regs_row(cap, f)
    out = []
    for n, bpp in ((1, 4), (2, 4), (3, 2)):
        img, _ = render_bg(vram, cg, int(r[f"bg{n}_map"]), int(r[f"bg{n}_chr"]), bpp, r[f"bg{n}_dw"] == "true", False)
        out.append(window(img, int(r[f"bg{n}_hs"]), int(r[f"bg{n}_vs"])))
    return out, vram, cg


def over(base, top):
    b = base.copy()
    b.alpha_composite(top)
    return b


class Font:
    """8 x 8 (FF2's ASCII tiles on BG3, palette 2) or 8 x 16 (the stage-name font) glyphs."""

    def __init__(self, vram, chr_word, cgram, pal, tall):
        self.vram, self.chr, self.tall = vram, chr_word, tall
        self.pal = [q4(c) for c in palette(cgram)[pal * 4:pal * 4 + 4]]

    def pens(self, ch):
        if self.tall:
            t = [decode_tile(self.vram, (self.chr * 2 + (ord(ch) + o) * 16) & 0xFFFF, 2) for o in (0x60, 0xA0)]
            return t[0] + t[1]
        return decode_tile(self.vram, (self.chr * 2 + ord(ch) * 16) & 0xFFFF, 2)

    def draw(self, img, x, y, text, colours=None, row_colours=None):
        """colours: pen 1-3 -> rgb (default the font's); row_colours(row) -> that map per glyph row"""
        px = img.load()
        for i, ch in enumerate(text):
            if ch == " ":
                continue
            g = self.pens(ch)
            for gy, row in enumerate(g):
                cm = row_colours(gy) if row_colours else (colours or {k: self.pal[k] for k in (1, 2, 3)})
                for gx, c in enumerate(row):
                    if c:
                        px[x + i * 8 + gx, y + gy] = q4(cm[c]) + (255,)

    def glyphs(self, text):
        return sorted(set(text) - {" "})


def cost(img, dim, name, report, transparent=(0, 0, 0)):
    """The project's conversion of an RGBA picture (alpha 0 or `transparent` = pen 15) into
    dim x dim tiles: unique tiles (identical blocks shared, no flips) and packed palettes.
    Returns (tiles, palettes, the picture in the fitted CPS-1 colours)."""
    w, h = img.size
    px = img.load()
    blocks, weights, where = [], Counter(), []
    for by in range(0, h, dim):
        for bx in range(0, w, dim):
            b = []
            for j in range(dim):
                row = []
                for i in range(dim):
                    x, y = bx + i, by + j
                    c = px[x, y] if x < w and y < h else (0, 0, 0, 0)
                    row.append(None if c[3] == 0 or c[:3] == transparent else q4(c[:3]))
                b.append(row)
            if any(c for r in b for c in r):
                blocks.append(b)
                where.append((bx, by))
                weights.update(c for r in b for c in r if c)
    changed = 0
    for n, b in enumerate(blocks):
        cs = {c for r in b for c in r if c}
        if len(cs) > 15:
            m = reduce_colours(cs, 15, weights)
            blocks[n] = [[m[c] if c else None for c in r] for r in b]
            changed += sum(1 for r in b for c in r if c and m[c] != c)
    sets = [{c for r in b for c in r if c} for b in blocks]
    pals = optimize_palettes(sets, limit=32, size=15, weights=weights)
    tiles = set()
    fitted = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    fp = fitted.load()
    for (bx, by), b, cs in zip(where, blocks, sets):
        pi, m, _ = best_palette(cs, pals, weights)
        changed += sum(1 for r in b for c in r if c and m[c] != c)
        tiles.add(tuple(tuple(15 if c is None else pals[pi].index(m[c]) for c in r) for r in b))
        for j, r in enumerate(b):
            for i, c in enumerate(r):
                if c and bx + i < w and by + j < h:
                    fp[bx + i, by + j] = m[c] + (255,)
    total = sum(1 for b in blocks for r in b for c in r if c)
    report.append(f"{name}: {len(blocks)} blocks of {dim} x {dim}, {len(tiles)} unique tiles, {len(pals)} palettes, "
                  f"{changed}/{total} pixels changed by the fit")
    return len(tiles), len(pals), fitted


def at43(img):
    return img.convert("RGB").resize((W43, H43), Image.NEAREST)


def main():
    cap, card, out = sys.argv[1:4]
    extra = sys.argv[4:]                     # captures with dumps every frame (out/ff2_title/menu), preferred
    os.makedirs(os.path.join(out, "title_mockups"), exist_ok=True)
    report = []

    # ---- FF2's title sequence over time ----
    sheet = Image.new("RGB", (3 * (W43 + 8), 4 * (H43 + 22)), (24, 24, 24))
    d = ImageDraw.Draw(sheet)
    for i, (f, label) in enumerate(SEQ):
        src = cap if f >= 6400 else os.path.join(os.path.dirname(cap), "overview")
        im = Image.open(os.path.join(src, "shots", f"f{f:06d}.png"))
        x, y = (i % 3) * (W43 + 8), (i // 3) * (H43 + 22)
        sheet.paste(at43(im), (x, y + 22))
        d.text((x + 4, y + 5), f"frame {label}", fill=(255, 255, 255))
    sheet.save(os.path.join(out, "ff2_title.png"))

    # ---- the steady frame from its dump ----
    (bg1, bg2, bg3), vram, cgram = layers(cap, STEADY)
    black = Image.new("RGBA", (256, 224), (0, 0, 0, 255))
    full = over(over(over(black, bg2), bg1), bg3)
    shot = Image.open(os.path.join(cap, "shots", f"f{STEADY:06d}.png")).convert("RGB")
    diff = sum(1 for a, b in zip(full.convert("RGB").getdata(), shot.getdata()) if a != b)
    report.append(f"steady frame {STEADY}: BG2 + BG1 + BG3 from the dump against the screenshot: {diff} pixels differ")
    menu = Font(vram, 0x4000, cgram, 2, False)
    cardv = open(card + ".vram", "rb").read()
    cardc = open(card + ".cgram", "rb").read()
    tall = Font(cardv, 0x4000, cardc, 1, True)

    # the logo (BG1 + BG2) and FF2's TM (BG3 row 15, columns 26-27) widened
    tm = Image.new("RGBA", (256, 224), (0, 0, 0, 0))
    tm.paste(bg3.crop((208, 128, 224, 144)), (208, 128))
    logo_w = widen(over(over(Image.new("RGBA", (256, 224), (0, 0, 0, 0)), bg2), bg1))
    tm_w = tm                                        # text unwidened: the TM cell pair moved to the widened 2's right
    bb = logo_w.getbbox()
    report.append(f"logo widened: box {bb} ({bb[2] - bb[0]} x {bb[3] - bb[1]})")

    # FF2's colours for the treatments
    cp = palette(cgram)
    pix1 = [c[:3] for c in widen(bg1).getdata() if c[3]]
    pix2 = [c[:3] for c in widen(bg2).getdata() if c[3]]

    def lum(c):
        return 0.3 * c[0] + 0.59 * c[1] + 0.11 * c[2]
    fire = sorted({c for c in pix1 if c[0] > 150 and c[0] > c[2] + 60}, key=lambda c: -lum(c))
    fire_hi, fire_mid, fire_lo = fire[len(fire) // 6], fire[len(fire) // 2], fire[(5 * len(fire)) // 6]
    blue = min({c for c in pix1 if c[2] > 120 and c[2] > c[0] + 60}, key=lum)
    steel = sorted({c for c in pix2}, key=lum)
    st_dark, st_mid, st_hi, st_top = steel[1], steel[len(steel) // 2], steel[(4 * len(steel)) // 5], steel[-1]

    # ---- costs of the parts ----
    # FINAL FIGHT slides (BG1 x) while the 2 stays (BG2) and only the 2's colours glint: two
    # CPS-1 layers, FINAL FIGHT drawn over the 2 as FF2 composites them
    nf1, pf1, ff_fit = cost(widen(bg1), 32, "FINAL FIGHT (BG1, widened) as scroll3 32 x 32", report)
    cost(widen(bg1), 16, "  (FINAL FIGHT as scroll2 16 x 16, for comparison)", report)
    n2s, p2s, two_fit = cost(widen(bg2), 16, "the metal 2 (BG2, widened) as 16 x 16 sprites (or scroll2)", report)
    logo_w = over(two_fit, ff_fit)
    # the 2's glint: the CGRAM states of BG2's palette over the capture
    glint = set()
    for f in range(7000, 7080, 8):
        pth = os.path.join(cap, "video", f"f{f:06d}.cgram")
        if os.path.exists(pth):
            glint.add(open(pth, "rb").read())
    report.append(f"CGRAM states seen 7000-7072 (the glint, dumps every 8 frames): {len(glint)}")

    # the flame 2: FF2 animates it by sprite cels (OAM, every 10 frames) and colours: the burning
    # 2 in sprite palette 7; the dying flames take sprite palette 7, 6, ... 0 frame by frame (eight
    # fade levels). Cels are compared in FF2's pens (shape only) from the OAM dumps (every 8
    # frames: no 10-frame cel is missed; every frame where a per-frame capture is given), widened
    # and cut into 16 x 16 sprite tiles; the palettes and their colour states are counted apart
    cels, pals_used, cg_states = [], Counter(), set()
    x0, y0, x1, y1 = FLAME_BOX
    for f in range(FLAME[0], FLAME[1]):
        src = next((c for c in extra + [cap] if os.path.exists(os.path.join(c, "video", f"f{f:06d}.oam"))), None)
        if src is None:
            continue
        p = os.path.join(src, "video", f"f{f:06d}")
        r = regs_row(src, f)
        oam, vr, cgr = (open(p + e, "rb").read() for e in (".oam", ".vram", ".cgram"))
        idx = [[-1] * 256 for _ in range(256)]
        fpals = set()
        for e in reversed(oam_entries(oam, int(r["objmode"]))):
            for ty in range(e["h"] // 8):
                for tx in range(e["w"] // 8):
                    t = e["tile"]
                    n = (t & 0x100) | ((((t >> 4) + ty) & 0x0F) << 4) | (((t & 0x0F) + tx) & 0x0F)
                    word = int(r["objbase"]) + (n & 0xFF) * 16 + (int(r["objoff"]) if n & 0x100 else 0)
                    rows = decode_tile(vr, word * 2, 4)
                    dx = (e["w"] // 8 - 1 - tx) if e["hf"] else tx
                    dy = (e["h"] // 8 - 1 - ty) if e["vf"] else ty
                    for yy in range(8):
                        for xx in range(8):
                            c = rows[7 - yy if e["vf"] else yy][7 - xx if e["hf"] else xx]
                            X, Y = e["x"] + dx * 8 + xx, (e["y"] + dy * 8 + yy) & 0xFF
                            if c and 0 <= X < 256 and Y < 256:
                                idx[Y][X] = c
                                if x0 <= X < x1 and y0 <= Y < y1:
                                    fpals.add(e["pal"])
        cel = tuple(tuple(idx[y][x0:x1]) for y in range(y0, y1))
        if any(v >= 0 for row in cel for v in row):
            if cel not in cels:
                cels.append(cel)
            pals_used.update(fpals)
            cg_states.update(cgr[256 + 32 * q:256 + 32 * q + 32] for q in fpals)
    ftiles, blocks = set(), 0
    for cel in cels:
        w = [[row[(2 * X) // 3] for X in range(len(row) * 3 // 2)] for row in cel]
        for by in range(0, len(w), 16):
            for bx in range(0, len(w[0]), 16):
                b = tuple(tuple(w[by + j][bx + i] if by + j < len(w) and bx + i < len(w[0]) else -1
                                for i in range(16)) for j in range(16))
                if any(v >= 0 for r_ in b for v in r_):
                    blocks += 1
                    ftiles.add(b)
    nf = len(ftiles)
    report.append(f"flame 2: {len(cels)} distinct cels (shapes) in the OAM dumps (every 8 frames; every frame where given) "
                  f"{FLAME[0]}-{FLAME[1]} (FF2 sprite palettes {sorted(pals_used)}, {len(cg_states)} distinct 16-colour "
                  f"palettes among them), widened: {blocks} sprite blocks, "
                  f"{nf} unique 16 x 16 tiles")

    glyph_have = set(" .0123456789ABCDEFGHIJKLMNOPRSTUVWY")     # hud3_code's converted ASCII tiles
    need = set("INSERT COIN PUSH START FREE PLAY CREDIT 0123456789 # CAPCOM CO.,LTD. 1993 ARCADE EDITION")
    missing = sorted(need - glyph_have)
    report.append(f"text in FF2's ASCII font (the HUD font already in scroll1): glyphs to add {missing} "
                  f"('#' is FF2's copyright sign): {len(missing)} scroll1 units")
    tall_text = "ARCADE EDITION"
    report.append(f"stage-name font for '{tall_text}': {len(tall.glyphs(tall_text))} letters "
                  f"{''.join(tall.glyphs(tall_text))} x 2 cells = {2 * len(tall.glyphs(tall_text))} scroll1 units")

    # ---- the options ----
    LOGO_DX = 12                            # FF2's logo + TM sit 12 px left of centre once widened: centred
    SUB_Y, MSG_Y, BOT_Y = 144, 168, 200     # identity line, message (row 21), copyright / CREDIT (row 25)
    right = int(bb[2]) + 8 + LOGO_DX        # identity right-aligned to the widened 2's right edge (+ TM)

    def base():
        img = Image.new("RGBA", (384, 224), (0, 0, 0, 255))
        img.alpha_composite(logo_w, (LOGO_DX, 0))
        img.alpha_composite(tm.crop((208, 128, 224, 144)), (int(bb[2]) - 4 + LOGO_DX, 128))
        return img

    def centred(img, y, text, font=menu):
        font.draw(img, (384 - 8 * len(text)) // 2, y, text)

    def states(identity):
        a = base(); identity(a)
        centred(a, MSG_Y, "INSERT COIN")
        centred(a, BOT_Y, "# CAPCOM CO.,LTD. 1993")
        b = base(); identity(b)
        centred(b, MSG_Y, "PUSH START")
        centred(b, BOT_Y, "CREDIT 2")
        return a, b

    tx = right - 8 * len(tall_text)

    def opt_a(img):
        menu.draw(img, tx, SUB_Y + 4, tall_text)

    def opt_b(img):
        tall.draw(img, tx, SUB_Y, tall_text)

    def opt_c(img):
        top = {1: blue, 2: fire_lo, 3: fire_hi}
        bot = {1: blue, 2: fire_lo, 3: fire_mid}
        tall.draw(img, tx, SUB_Y, tall_text, row_colours=lambda r: top if r < 8 else bot)

    def opt_d(img):
        x0, x1, y0 = tx - 8, right + 8, SUB_Y - 1
        dr = ImageDraw.Draw(img)
        st_top_, st_hi_, st_mid_, st_dark_ = (q4(c) for c in (st_top, st_hi, st_mid, st_dark))
        dr.rectangle((x0, y0, x1 - 1, y0 + 17), fill=st_hi_ + (255,))
        dr.line((x0, y0, x1 - 1, y0), fill=st_top_ + (255,))
        dr.line((x0, y0 + 15, x1 - 1, y0 + 15), fill=st_mid_ + (255,))
        dr.line((x0, y0 + 16, x1 - 1, y0 + 16), fill=st_dark_ + (255,))
        dr.line((x0, y0 + 17, x1 - 1, y0 + 17), fill=(0, 0, 0, 255))
        dr.line((x0, y0, x0, y0 + 16), fill=st_top_ + (255,))
        dr.line((x1 - 1, y0, x1 - 1, y0 + 16), fill=st_dark_ + (255,))
        menu.draw(img, tx, SUB_Y + 5, tall_text, colours={1: st_dark, 2: st_dark, 3: st_top})

    options = [
        ("A  subtitle in FF2's menu font", opt_a,
         "0 tiles (the HUD font), 0 palettes (the shell's text palette)"),
        ("B  FF2's stage-name font (white, blue edge)", opt_b,
         f"{2 * len(tall.glyphs(tall_text))} scroll1 units, 1 palette"),
        ("C  stage-name font in the logo's fire colours", opt_c,
         f"B's {2 * len(tall.glyphs(tall_text))} units, 2 palettes (top / bottom half)"),
        ("D  plate in the metal 2's colours", opt_d, None),
    ]
    plate = Image.new("RGBA", (384, 224), (0, 0, 0, 0))
    opt_d(plate)
    plate_only = Image.new("RGBA", (384, 224), (0, 0, 0, 0))
    pp = plate.load()
    po = plate_only.load()
    for y in range(SUB_Y - 1, SUB_Y + 17):
        for x in range(tx - 8, right + 8):
            po[x, y] = pp[x, y]
    nd, pd, _ = cost(plate_only.crop((tx - 8, SUB_Y - 1, right + 8, SUB_Y + 17)), 16, "option D's plate with its text baked in, 16 x 16", report)
    options[3] = (options[3][0], opt_d, f"{nd} scroll2 tiles, {pd} palette(s) (text baked into the plate)")

    lab = 22
    grid = Image.new("RGB", (2 * (W43 + 8), len(options) * (H43 + lab)), (24, 24, 24))
    d = ImageDraw.Draw(grid)
    for i, (name, fn, c) in enumerate(options):
        a, b = states(fn)
        tag = name.split()[0]
        a.convert("RGB").save(os.path.join(out, "title_mockups", f"{tag}_attract.png"))
        b.convert("RGB").save(os.path.join(out, "title_mockups", f"{tag}_credit.png"))
        y = i * (H43 + lab)
        grid.paste(at43(a), (0, y + lab))
        grid.paste(at43(b), (W43 + 8, y + lab))
        d.text((4, y + 5), f"{name}   [{c}]", fill=(255, 255, 255))
        d.text((W43 + 12, y + 5), "credited: PUSH START, CREDIT 2 (the copyright line gives way, as in Final Fight)",
               fill=(200, 200, 200))
        report.append(f"option {name}: {c}")
    grid.save(os.path.join(out, "title_mockups.png"))
    report.append(f"layout (384 x 224): logo FF2's lines, widened; identity lines {SUB_Y}-{SUB_Y + 15} right-aligned "
                  f"to x {right}; message line {MSG_Y} (row {MSG_Y // 8}); copyright / CREDIT line {BOT_Y} (row {BOT_Y // 8})")
    report.append(f"colours: fire {fire_hi} {fire_mid} {fire_lo}, edge {blue}; steel {st_top} {st_hi} {st_mid} {st_dark}")
    open(os.path.join(out, "title_costs.txt"), "w").write("\n".join(report) + "\n")
    print("\n".join(report))


if __name__ == "__main__":
    main()
