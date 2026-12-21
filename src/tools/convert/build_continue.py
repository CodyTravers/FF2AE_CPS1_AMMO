"""FF2's continue screen for CPS-1 (docs/re/continue.md), from your own FF2 ROM.

usage: python3 -I build_continue.py <ff2 rom> --table <d_continue table> <assets dir> [--preview <png>]

--table: the continue screen's frames built from the ROM (cont_art.use_rom: tools/rombuild/d_screens.py and
tools/rombuild/recorded/d_continue.tsv).

--preview draws every figure and head cel in its three colour sets and layout A with three
characters (the masks to check by eye).

Run after build_select.py and build_title_screen.py: the tiles go after theirs
(sprite codes from TITLE2_SPR_END, scroll2 from SELECT_SC2_END, scroll3 from
TITLE2_SC3_END, scroll1 from TITLE2_SC1_END; scroll1 palettes from
TITLE2_SC1_PAL_END), so their outputs stay as they are and a second run gives
the same assets. The art comes from the table's frames of FF2's continue screen
(tools/convert/cont_art.py reads them):

- the figures: FF2's BG1 pictures cut out of the wall (cont_art.Scene), as
  16 x 16 sprites widened 1.5 times: the six two-player figures (left and
  right art of each character, cont_art.CANON; three players use left,
  right, left) and the three one-player pictures. Each figure in the
  player's colour set: set 0 FF2's, set 1 the costume turned to FF2's
  second-player hue, set 2 build_palettes3.THIRD; the costume pixels are
  marked per figure by hand (COSTUME: rectangles in FF2 pixels of the
  figure, and the costume's hue band), Maki's hair (HAIR: rectangles and
  the blonde band) keeps FF2's colours in every set. Each pixel's
  colour is the tuple of its colours in the three sets, so one tile serves
  every set and a set is a palette load (at most ART_PALS palettes a
  figure);
- the heads: FF2's head cels per character (the idle animation and the
  relief one, $83:D9B5), sprites in the player's set (Haggar's sash and
  Carlos's collar are costume, Maki's hair FF2's), widened at the column
  parity they take;
- the waterfalls: FF2's 32 x 40 unit repeated down the picture (pens) in
  its own palette with FF2's six palettes in turn, the splash's three cels;
- the water (BG2): widened, every other pixel transparent (CPS-1 has no
  colour math: FF2 adds it at half), on scroll2;
- the wall: one picture's wall with its figure cells filled from the same
  row (cont_art.wall_picture), widened, on scroll3: 240 pixels for one and
  two players, 360 for three (the wall again after 160 FF2 pixels, the join
  under the second waterfall);
- the text: FF2's continue font (8 x 16: CONTINUE, PLAYER SELECT, digits)
  and GAME OVER (16 x 16) on scroll1, unwidened as the shell's text;
  CONTINUE kerned (FF2's 'I' leaves a gap after the 'T' in its own screen);
- PLAYER SELECT's portraits: FF2's 32 x 32 sprites, widened.

Writes the tiles into <assets dir>/gfx.bin and continue_assets.h / .c.
"""
import colorsys
import os
import re
import sys
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "re"))
import build_palettes3 as bp  # noqa: E402
import cont_art as ca  # noqa: E402
from cps1_gfx import best_palette, cps_colour, encode_16, encode_32, encode_8_pair, optimize_palettes, reduce_colours  # noqa: E402
from cps1_board import board  # noqa: E402

BOARD = board()   # the graphics layout (cps1_board.py, CPS1_BOARD)
SPR_LAST, SC2_LAST, SC3_LAST, SC1_LAST = (BOARD.last("spr"), BOARD.last("sc2") - 1, BOARD.last("sc3") - 1,
                                      BOARD.last("sc1") - 1)   # the scroll layers' last codes stay blank
ART_PALS = 8              # sprite palettes per figure (player slot k: palettes 8k .. 8k + 7)
SETS = 3
# the arts: index character * 2 + side (0 left, 1 right) for the two-player figures,
# 6 + character for the one-player pictures
ARTS = [(0, "L"), (0, "R"), (1, "L"), (1, "R"), (2, "L"), (2, "R"), (0, None), (1, None), (2, None)]

# costume pixels, by hand per figure: rectangles (x0, y0, x1, y1) in FF2 pixels of the
# figure (80 wide for a two-player figure, 160 for a one-player picture) and the hue band
# (centre, half width in degrees, least saturation); the darkest costume colour counts
# only next to a lighter costume pixel (Maki's dress shadow is also her arms' outline)
COSTUME_HUE = {0: (0, 14, 0.66), 1: (80, 20, 0.45), 2: (212, 22, 0.40)}
COSTUME = {
    (0, "L"): [(18, 66, 60, 128)], (0, "R"): [(18, 66, 60, 128)], (0, None): [(62, 66, 104, 128)],
    (1, "L"): [(0, 50, 80, 128)], (1, "R"): [(0, 50, 80, 128)], (1, None): [(0, 50, 160, 128)],
    (2, "L"): [(0, 50, 80, 128)], (2, "R"): [(0, 50, 80, 128)], (2, None): [(0, 50, 160, 128)],
}
# the heads (FF2 pixels from the cel's origin, its feet): Haggar's sash, Carlos's collar
HEAD_COSTUME = {0: [], 1: [(0, -20, 16, 1)], 2: [(-24, -16, 32, 1)]}
# Maki's hair: rectangles and the blonde band (hue 28-47 degrees, saturation 0.55 and
# more), with the dark brown next to it (hue 20-26, value 0.5 and less, saturation 0.8);
# never costume: FF2's colours in every set
HAIR = {(0, "L"): [(57, 60, 80, 128)], (0, "R"): [(57, 60, 80, 128)], (0, None): [(101, 60, 126, 128)]}
HEAD_HAIR = {0: [(-24, -52, 24, -10)]}        # the head's hair (the neck below it left out)


def hsv(c):
    return colorsys.rgb_to_hsv(*(x / 255 for x in c))


def q4(c):
    return tuple((x >> 4) * 17 for x in c)


def in_rects(x, y, rects):
    return any(x0 <= x < x1 and y0 <= y < y1 for x0, y0, x1, y1 in rects)


def costume_pixels(px, ch, rects):
    """{(x, y)} of costume colour inside the rectangles (px: {(x, y): rgb})"""
    centre, half, smin = COSTUME_HUE[ch]
    cand = set()
    for (x, y), c in px.items():
        if not in_rects(x, y, rects):
            continue
        h, s, v = hsv(c)
        if s >= smin and v > 0.15 and bp.hue_dist(h, centre / 360) * 360 <= half:
            cand.add((x, y))
    if not cand:
        return cand
    dark = min(hsv(px[p])[2] for p in cand)
    lighter = {p for p in cand if hsv(px[p])[2] > dark}
    return {p for p in cand if p in lighter or
            any((p[0] + dx, p[1] + dy) in lighter for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)))}


def hair_pixels(px, rects):
    def blonde(c):
        h, s, v = hsv(c)
        return 28 <= h * 360 <= 47 and s >= 0.55

    def dark(c):
        h, s, v = hsv(c)
        return 20 <= h * 360 <= 26 and v <= 0.5 and s >= 0.8
    light = {p for p, c in px.items() if in_rects(p[0], p[1], rects) and blonde(c)}
    return light | {p for p, c in px.items() if in_rects(p[0], p[1], rects) and dark(c) and
                    any((p[0] + dx, p[1] + dy) in light for dx in (-1, 0, 1) for dy in (-1, 0, 1))}


def mean_hue(cols):
    import math
    x = y = 0.0
    for c in cols:
        h, s, _ = hsv(c)
        x += s * math.cos(2 * math.pi * h)
        y += s * math.sin(2 * math.pi * h)
    return (math.atan2(y, x) / (2 * math.pi)) % 1.0


def set_hues(rom):
    """set 1's costume hue per character: FF2's second-player sprite colours ($82:E814 + 3)"""
    ids = [rom[bp.lorom(0x82E814 + c)] for c in range(6)]
    return {c: bp.mean_hue(bp.rom_palette(rom, ids[c + 3]), bp.costume(bp.rom_palette(rom, ids[c]), bp.rom_palette(rom, ids[c + 3])))
            for c in range(3)}


def costume_maps(cols, ch, hue1):
    """[{FF2 colour: colour}] per set for a figure's costume colours (build_palettes3's rule:
    each colour keeps its offset from the costume's mean hue, its saturation and lightness)"""
    cost = sorted(set(cols))
    out = [{c: c for c in cost}]
    if not cost:
        return out * SETS
    m = mean_hue(cost)
    for v in (1, 2):
        look = ("hue", hue1[ch] * 360) if v == 1 else bp.THIRD[ch]
        mp = {}
        for c in cost:
            h, s, val = hsv(c)
            if look[0] == "hue":
                nh, ns, nv = (h - m + look[1] / 360) % 1, s, val
            else:
                nh, ns, nv = h, 0.07, min(1.0, 0.25 + 0.85 * val)
            r, g, b = colorsys.hsv_to_rgb(nh, ns, nv)
            mp[c] = (round(r * 255), round(g * 255), round(b * 255))
        out.append(mp)
    return out


def keyed(px, costume, cmaps):
    """{(x, y): key}: a key is the pixel's colour in each set, CPS-1's 4 bits"""
    out = {}
    for p, c in px.items():
        if p in costume:
            k = tuple(q4(cmaps[v][c]) for v in range(SETS))
        else:
            k = (q4(c),) * SETS
        out[p] = k
    return out


def flat(k):
    return tuple(x for c in k for x in c)


def widen(px, x0=0):
    """{(x, y): v} at FF2 columns from x0 (even) -> CPS-1 columns (X shows (2X) // 3)"""
    if not px:
        return {}
    hi = max(x for x, y in px) + 1
    cols = {}
    for (x, y), v in px.items():
        cols.setdefault(x, {})[y] = v
    out = {}
    for X in range(0, (hi - x0) * 3 // 2 + 2):
        for y, v in cols.get(x0 + (2 * X) // 3, {}).items():
            out[(X, y)] = v
    return out


class Tiles:
    """16 x 16 tile codes (sprites or scroll2), identical pen blocks shared"""

    def __init__(self, gfx, first, last, name):
        self.gfx, self.next, self.last, self.name, self.seen = gfx, first, last, name, {}
        self.first = first

    def code(self, pens):
        data = bytes(encode_16(pens))
        if data not in self.seen:
            if self.next > self.last:
                raise SystemExit(f"{self.name} region full")
            BOARD.put(self.gfx, {"sprite": "spr", "scroll2": "sc2"}[self.name], self.next, data)
            self.seen[data] = self.next
            self.next += 1
        return self.seen[data]


def sprite_image(kpx, tiles, pal_limit, report, name, origin=(0, 0)):
    """keyed pixels {(X, Y): key} -> pieces [(dx, dy, code, palette)] (dx, dy from origin, the
    16 x 16 grid from the image's top left), palettes [[key] * <= 15]"""
    xs = [x for x, y in kpx]
    ys = [y for x, y in kpx]
    x0, y0 = min(xs), min(ys)
    weights = Counter(kpx.values())
    blocks = {}
    for (x, y), k in kpx.items():
        blocks.setdefault(((x - x0) // 16, (y - y0) // 16), {})[((x - x0) % 16, (y - y0) % 16)] = k
    changed = 0
    for b, m in blocks.items():
        cs = set(m.values())
        if len(cs) > 15:
            red = reduce_colours({flat(c) for c in cs}, 15, Counter({flat(c): n for c, n in weights.items()}))
            back = {flat(c): c for c in cs}
            for p in m:
                nk = back[red[flat(m[p])]]
                changed += nk != m[p]
                m[p] = nk
    sets = [{flat(k) for k in m.values()} for m in blocks.values()]
    fw = Counter({flat(c): n for c, n in weights.items()})
    pals = optimize_palettes(sets, limit=pal_limit, size=15, weights=fw)
    pieces = []
    for (bx, by), m in sorted(blocks.items(), key=lambda t: (t[0][1], t[0][0])):
        cs = {flat(k) for k in m.values()}
        pi, mp, _ = best_palette(cs, pals, fw)
        pens = [[15] * 16 for _ in range(16)]
        for (x, y), k in m.items():
            f = mp[flat(k)]
            changed += f != flat(k)
            pens[y][x] = pals[pi].index(f)
        pieces.append((x0 + bx * 16 - origin[0], y0 + by * 16 - origin[1], tiles.code(pens), pi))
    report.append(f"{name}: {len(pieces)} pieces, {len(pals)} palettes, {changed}/{len(kpx)} pixels changed by the fit")
    return pieces, pals


def pal_words(pal, v, size=16, transparent=15):
    """a fitted palette (flat keys) in set v as CPS-1 words, pen 15 transparent"""
    out = [cps_colour(f[3 * v:3 * v + 3]) for f in pal] + [0] * (size - len(pal))
    return out[:size]


def write_preview(path, previews):
    """each figure and head cel in its three colour sets (the keyed pixels), and layout A with
    Haggar, Carlos and Maki (left, right, left art; sets 0, 2, 1)"""
    from PIL import Image, ImageDraw

    def draw(kpx, v, ox=0, oy=0, img=None):
        xs = [x for x, y in kpx]
        ys = [y for x, y in kpx]
        if img is None:
            img = Image.new("RGB", (max(xs) - min(xs) + 1, max(ys) - min(ys) + 1), (40, 0, 40))
            ox, oy = -min(xs), -min(ys)
        for (x, y), k in kpx.items():
            img.putpixel((x + ox, y + oy), k[v])
        return img
    cells = []
    for name, kpx in previews:
        imgs = [draw(kpx, v) for v in range(SETS)]
        w = sum(i.width for i in imgs) + 8 * SETS
        h = max(i.height for i in imgs) + 14
        c = Image.new("RGB", (w, h), (20, 20, 20))
        x = 0
        for i in imgs:
            c.paste(i, (x, 14))
            x += i.width + 8
        ImageDraw.Draw(c).text((2, 1), name + ": sets 0, 1, 2", fill=(255, 255, 0))
        cells.append(c)
    figs = dict(previews)
    lay = Image.new("RGB", (384, 160), (0, 0, 0))
    for k, (name, v) in enumerate((("Haggar L", 0), ("Carlos R", 2), ("Maki L", 1))):
        draw(figs[name], v, 12 + 120 * k, 16, lay)
    cells.append(lay.resize((768, 320)))
    W = 1600
    rows, row, x, h = [], [], 0, 0
    for c in cells:
        if x + c.width > W and row:
            rows.append((row, h))
            row, x, h = [], 0, 0
        row.append(c)
        x += c.width + 6
        h = max(h, c.height)
    rows.append((row, h))
    out = Image.new("RGB", (W, sum(h + 6 for r, h in rows)), (10, 10, 10))
    y = 0
    for r, h in rows:
        x = 0
        for c in r:
            out.paste(c, (x, y))
            x += c.width + 6
        y += h + 6
    out.save(path)


def asset_end(out, header, macro):
    h = open(os.path.join(out, header)).read()
    return int(re.search(macro + r" (0x[0-9a-fA-F]+|\d+)", h).group(1), 0)


def main():
    args = sys.argv[1:]
    preview = None
    if "--preview" in args:
        i = args.index("--preview")
        preview = args[i + 1]
        del args[i:i + 2]
    if len(args) != 4 or args[1] != "--table":
        raise SystemExit(__doc__)
    sys.path.insert(0, os.path.join(HERE, "..", "rombuild"))
    import d_screens as ds
    import ff2_image as fi
    rom_path, _, table, out = args
    rom = fi.load_rom(rom_path)
    ca.use_rom(rom, ds.Table(table))
    root = "-"
    gfx = BOARD.load_gfx(os.path.join(out, "gfx.bin"))
    report = []
    spr = Tiles(gfx, asset_end(out, "title2_assets.h", "TITLE2_SPR_END"), SPR_LAST, "sprite")
    sc2 = Tiles(gfx, asset_end(out, "select_assets.h", "SELECT_SC2_END"), SC2_LAST, "scroll2")
    sc3_first = asset_end(out, "title2_assets.h", "TITLE2_SC3_END")
    sc1_first = asset_end(out, "title2_assets.h", "TITLE2_SC1_END")
    sc1_pal0 = asset_end(out, "title2_assets.h", "TITLE2_SC1_PAL_END")
    hue1 = set_hues(rom)
    C = []                                                     # C source lines
    H = []                                                     # header lines

    def arr(ctype, name, vals, per=12):
        C.append(f"const {ctype} {name}[{len(vals)}] = {{")
        for i in range(0, len(vals), per):
            C.append("    " + ", ".join(str(v) for v in vals[i:i + per]) + ",")
        C.append("};")

    # ---- figures ----
    figs, scenes = ca.figures(root)
    pieces_all, art_first, art_w, art_pals, art_pal_words, head_pos = [], [], [], [], [], []
    masks_report = []
    previews = []
    for a, (ch, side) in enumerate(ARTS):
        img, head, scene = figs[(ch, side)]
        p = img.load()
        px = {(x, y): p[x, y][:3] for y in range(img.height) for x in range(img.width) if p[x, y][3]}
        cost = costume_pixels(px, ch, COSTUME[(ch, side)])
        hair = hair_pixels(px, HAIR.get((ch, side), []))
        cost -= hair
        cmaps = costume_maps([px[q] for q in cost], ch, hue1)
        masks_report.append(f"{ca.NAMES[ch]} {side or '1P'}: {len(cost)} costume pixels in {len(set(px[q] for q in cost))} colours, "
                            f"{len(hair)} hair pixels")
        kpx = widen(keyed(px, cost, cmaps))
        previews.append((f"{ca.NAMES[ch]} {side or '1P'}", kpx))
        pieces, pals = sprite_image(kpx, spr, ART_PALS, report, f"figure {ca.NAMES[ch]} {side or '1P'}", (0, 0))
        art_first.append(len(pieces_all))
        pieces_all += pieces
        art_w.append(img.width * 3 // 2)
        art_pals.append(len(pals))
        art_pal_words.append([[w for pal in pals for w in pal_words(pal, v)] + [0] * 16 * (ART_PALS - len(pals)) for v in range(SETS)])
        head_pos.append(head)
    art_first.append(len(pieces_all))
    report += masks_report

    # ---- heads ----
    head_cels, head_idle, head_relief = {}, {}, {}
    head_first, head_pal = [], []
    head_pieces = []
    cel_order = {}
    for ch in range(3):
        cels, idle, relief, hold = ca.head_cels(rom, root, ch)
        order = sorted(cels)
        cel_order[ch] = order
        head_idle[ch] = [order.index(f) for f, d, fl in idle]
        seq = []
        for f, d, fl in relief[:hold + 1]:
            if not seq or seq[-1] != f:
                seq.append(f)
        head_relief[ch] = [order.index(f) for f in seq]
        # one palette per character over all its cels (sprite palette 4's colours, keyed)
        allpx = {}
        for i, f in enumerate(order):
            pens, cols = cels[f]
            for (x, y), c in pens.items():
                allpx[(i, x, y)] = cols[c]
        cost = set()
        hair = set()
        for i, f in enumerate(order):
            pens, cols = cels[f]
            px = {(x, y): cols[c] for (x, y), c in pens.items()}
            cost |= {(i,) + q for q in costume_pixels(px, ch, HEAD_COSTUME[ch])} if HEAD_COSTUME[ch] else set()
            hair |= {(i,) + q for q in hair_pixels(px, HEAD_HAIR.get(ch, []))}
        cost -= hair
        cmaps = costume_maps([allpx[q] for q in cost], ch, hue1)
        kall = keyed(allpx, cost, cmaps)
        for i in range(len(order)):
            previews.append((f"{ca.NAMES[ch]} head {hex(order[i])}", widen({(x + 64, y + 64): k for (j, x, y), k in kall.items() if j == i})))
        keys = Counter(kall.values())
        fk = Counter({flat(k): n for k, n in keys.items()})
        pal = sorted({flat(k) for k in keys})
        if len(pal) > 15:
            red = reduce_colours(set(pal), 15, fk)
            pal = sorted(set(red.values()))
        else:
            red = {k: k for k in pal}
        head_pal.append([pal_words(pal, v) for v in range(SETS)])
        firsts = []
        for par in (0, 1):
            for i, f in enumerate(order):
                firsts.append(len(head_pieces))
                kp = {(x + 64 + par, y + 64): red[flat(kall[(i, x, y)])] for (x, y) in cels[f][0]}
                w = widen({k: v for k, v in kp.items()}, 0)
                # the origin at FF2 column 64 + par: CPS column (64 + par) * 3 // 2 ... (widened from 0)
                ox = ((64 + par) * 3 + 1) // 2
                blocks = {}
                for (x, y), k in w.items():
                    blocks.setdefault(((x - ox + 64) // 16, (y - 64 + 64) // 16), {})[((x - ox + 64) % 16, (y - 64 + 64) % 16)] = k
                for (bx, by), m in sorted(blocks.items(), key=lambda t: (t[0][1], t[0][0])):
                    pens = [[15] * 16 for _ in range(16)]
                    for (x, y), k in m.items():
                        pens[y][x] = pal.index(k)
                    head_pieces.append((bx * 16 - 64, by * 16 - 64, spr.code(pens), 0))
            firsts.append(len(head_pieces))
        head_first.append(firsts)
        report.append(f"heads {ca.NAMES[ch]}: cels {[hex(f) for f in order]}, idle {head_idle[ch]}, relief {head_relief[ch]}, "
                      f"{len(pal)} colours")
    # each art's head: the origin in CPS-1 pixels from the art's top left, the column parity
    head_x, head_y, head_par = [], [], []
    for a, (ch, side) in enumerate(ARTS):
        hx, hy = ca.head_origin(rom, figs[(ch, side)][2], 4 if side in (None, "L") else 5)
        if side == "R":
            hx -= 80
        head_x.append((hx * 3 + 1) // 2)
        head_y.append(hy)
        head_par.append(hx & 1)

    # ---- waterfall, splash ----
    units, splashes, fpals = ca.waterfall(root)
    unit = units[0]
    col = {}
    PHASE = 11                                        # FF2's water line at the count's start (163) less the picture's top, mod 40
    for y in range(ca.PIC_H):
        for x in range(32):
            c = unit[(y - PHASE) % 40][x]
            if c:
                col[(x, y)] = c
    wcol = widen(col)
    fall_pieces = []
    for by in range(ca.PIC_H // 16):
        for bx in range(3):
            pens = [[15] * 16 for _ in range(16)]
            for y in range(16):
                for x in range(16):
                    c = wcol.get((bx * 16 + x, by * 16 + y))
                    if c:
                        pens[y][x] = c - 1
            fall_pieces.append((bx * 16, by * 16, spr.code(pens), 0))
    splash_pieces = []
    for sp in splashes[:3]:
        wsp = widen({(x, y): c for y in range(32) for x in range(32) if sp[y][x]})
        for by in range(2):
            for bx in range(3):
                pens = [[15] * 16 for _ in range(16)]
                for y in range(16):
                    for x in range(16):
                        c = wsp.get((bx * 16 + x, by * 16 + y))
                        if c:
                            pens[y][x] = c - 1
                splash_pieces.append((bx * 16, by * 16, spr.code(pens), 0))
    fall_pal = [[cps_colour(q4(c)) for c in p[1:16]] + [0] for p in fpals]

    # ---- portraits ----
    port = ca.portraits(root)
    port_pieces, port_pal = [], []
    for ch in range(3):
        pens, cols = port[ch]
        w = widen(pens)
        for by in range(2):
            for bx in range(3):
                pp = [[15] * 16 for _ in range(16)]
                for y in range(16):
                    for x in range(16):
                        c = w.get((bx * 16 + x, by * 16 + y))
                        if c:
                            pp[y][x] = c - 1
                port_pieces.append((bx * 16, by * 16, spr.code(pp), 0))
        port_pal.append([cps_colour(q4(c)) for c in cols[1:16]] + [0])

    # ---- water: scroll2, every other pixel ----
    wpens, wpal_of, wcols = ca.water(root)
    WROWS = len(wpens)
    wpx = {}
    for y in range(WROWS):
        for x in range(160):
            c = wpens[y][x]
            if c:
                wpx[(x, y)] = q4(wcols[wpal_of[y][x]][c])
    ww = widen(wpx)
    water_cols = sorted(set(ww.values()))
    if len(water_cols) > 15:
        raise SystemExit("the water's colours do not fit one palette")
    WW, WH = 240 // 16, (WROWS + 15) // 16
    water_code = []
    for by in range(WH):
        for bx in range(WW):
            pens = [[15] * 16 for _ in range(16)]
            for y in range(16):
                for x in range(16):
                    X, Y = bx * 16 + x, by * 16 + y
                    c = ww.get((X, Y))
                    if c is not None and (X + Y) & 1:
                        pens[y][x] = water_cols.index(c)
            water_code.append(sc2.code(pens))
    water_pal = [cps_colour(c) for c in water_cols] + [0] * (16 - len(water_cols))

    # ---- wall: scroll3, the 240-pixel wall (one and two players) and the 360-pixel one
    # (three: the wall again after 160 FF2 pixels, its join under the second waterfall) ----
    wall = ca.wall_picture(root)
    wp = wall.load()
    wallpx = {(x, y): q4(wp[x, y][:3]) for y in range(128) for x in range(160) if wp[x, y][3]}
    wwall = widen(wallpx)
    wide3 = dict(wwall)
    wide3.update({(x + 240, y): c for (x, y), c in wwall.items() if x < 120})
    blocks = []
    for k, (src, w) in enumerate(((wwall, 240), (wide3, 360))):
        for by in range(4):
            for bx in range(12):
                blk = {}
                for y in range(32):
                    for x in range(32):
                        X = bx * 32 + x
                        c = src.get((X, by * 32 + y)) if X < w else None
                        if c is not None:
                            blk[(x, y)] = c
                blocks.append((k, bx, by, blk))
    sets3 = [set(b[3].values()) for b in blocks if b[3]]
    pals3 = optimize_palettes(sets3, limit=8, size=15, weights=Counter(wide3.values()))
    sc3 = {}
    sc3_next = sc3_first
    wall_code, wall_attr = [], []
    for k, bx, by, blk in blocks:
        if not blk:
            wall_code.append(BOARD.blank["sc3"])
            wall_attr.append(0)
            continue
        pi, mp, _ = best_palette(set(blk.values()), pals3)
        pens = [[15] * 32 for _ in range(32)]
        for (x, y), c in blk.items():
            pens[y][x] = pals3[pi].index(mp[c])
        data = bytes(encode_32(pens))
        if data not in sc3:
            if sc3_next > SC3_LAST:
                raise SystemExit("scroll3 region full")
            BOARD.put(gfx, "sc3", sc3_next, data)
            sc3[data] = sc3_next
            sc3_next += 1
        wall_code.append(sc3[data])
        wall_attr.append(pi)
    wall_pal = []
    for p in pals3:
        wall_pal += [cps_colour(c) for c in p] + [0] * (16 - len(p))

    # ---- text: scroll1 ----
    font, over = ca.continue_font(root)
    sc1 = {}
    sc1_next = sc1_first

    def sc1_code(rows, cols, opaque):
        nonlocal sc1_next
        pens = [[(cols.index(c) if c is not None else (0 if opaque else 15)) for c in r] for r in rows]
        data = bytes(encode_8_pair(pens, pens))
        if data not in sc1:
            if sc1_next > SC1_LAST:
                raise SystemExit("scroll1 region full")
            BOARD.put(gfx, "sc1", sc1_next, data)
            sc1[data] = sc1_next
            sc1_next += 1
        return sc1[data]
    fcols = [(0, 0, 0)] + sorted({q4(c) for t in font.values() for half in t for r in half for c in r if c} - {(0, 0, 0)})
    ocols = [(0, 0, 0)] + sorted({q4(c) for t in over.values() for cell in t for r in cell for c in r if c} - {(0, 0, 0)})
    if len(fcols) > 15 or len(ocols) > 15:
        raise SystemExit("text colours")
    q = lambda rows: [[q4(c) if c else None for c in r] for r in rows]  # noqa: E731
    font_chars = "CONTIUEPLAYSR0123456789"
    font_code = []
    for chc in font_chars:
        top, bot = font[chc]
        font_code += [sc1_code(q(top), fcols, True), sc1_code(q(bot), fcols, True)]
    blank_code = sc1_code([[None] * 8] * 8, fcols, True)
    # CONTINUE kerned: each letter at its drawn columns, touching as the font's others do
    # (FF2's 'I' sits in columns 2-6 of its cell, which leaves a gap after the 'T'),
    # right-aligned in its eight cells so the count follows it
    word = [[None] * 64 for _ in range(16)]
    glyphs = []
    for chc in "CONTINUE":
        top, bot = font[chc]
        rows = q(top) + q(bot)
        cols_used = [x for x in range(8) if any(r[x] for r in rows)]
        glyphs.append((rows, min(cols_used), max(cols_used)))
    x = 64 - sum(x1 - x0 + 1 for rows, x0, x1 in glyphs)
    for rows, x0, x1 in glyphs:
        for y in range(16):
            for c in range(x0, x1 + 1):
                if rows[y][c]:
                    word[y][x + c - x0] = rows[y][c]
        x += x1 - x0 + 1
    word_code = [sc1_code([r[8 * c:8 * c + 8] for r in word[8 * h:8 * h + 8]], fcols, True) for h in (0, 1) for c in range(8)]
    over_chars = "GAMEOVR"
    over_code = []
    for chc in over_chars:
        over_code += [sc1_code(q(cell), ocols, False) for cell in over[chc]]
    sc1_pals = [[cps_colour(c) for c in fcols] + [0] * (16 - len(fcols)),
                [cps_colour(c) for c in ocols] + [0] * (16 - len(ocols))]
    open(os.path.join(out, "gfx.bin"), "wb").write(gfx)
    if preview:
        write_preview(preview, previews)

    # ---- write ----
    report.append(f"sprite codes 0x{spr.first:04x}-0x{spr.next - 1:04x} ({spr.next - spr.first}), scroll2 "
                  f"0x{sc2.first:04x}-0x{sc2.next - 1:04x} ({sc2.next - sc2.first}), scroll3 0x{sc3_first:04x}-0x{sc3_next - 1:04x} "
                  f"({sc3_next - sc3_first}), scroll1 0x{sc1_first:04x}-0x{sc1_next - 1:04x} ({sc1_next - sc1_first}); "
                  f"scroll1 palettes {sc1_pal0}-{sc1_pal0 + 1}")
    H += ["/* Generated by tools/convert/build_continue.py from your own FF2 captures. */",
          "#ifndef CONTINUE_ASSETS_H", "#define CONTINUE_ASSETS_H",
          "typedef struct { short dx, dy; unsigned short code; unsigned char pal, pad; } ContPiece;",
          f"#define CONT_ARTS {len(ARTS)}          /* character * 2 + side (0 left, 1 right); 6 + character: one-player pictures */",
          f"#define CONT_ART_PALS {ART_PALS}",
          f"extern const ContPiece cont_piece[{len(pieces_all)}];        /* the figures' pieces, CPS-1 pixels from the art's top left */",
          f"extern const unsigned short cont_art_first[{len(ARTS) + 1}];",
          f"extern const unsigned short cont_art_w[{len(ARTS)}];",
          f"extern const unsigned short cont_art_pal[{len(ARTS)}][{SETS}][{ART_PALS * 16}];   /* per colour set */",
          f"extern const short cont_head_x[{len(ARTS)}], cont_head_y[{len(ARTS)}];   /* the head's origin (CPS-1 x, FF2 y) from the art's top left */",
          f"extern const unsigned char cont_head_par[{len(ARTS)}];",
          "#define CONT_HEAD_CELS 5",
          f"extern const ContPiece cont_head_piece[{len(head_pieces)}];   /* from the cel's origin */",
          "extern const unsigned short cont_head_first[3][2 * CONT_HEAD_CELS + 2];   /* [character][parity * (cels + 1) + cel] */",
          "extern const unsigned char cont_head_cels[3];",
          "extern const unsigned short cont_head_pal[3][3][16];",
          "extern const unsigned char cont_head_idle[3][4], cont_head_idle_n[3];",
          "extern const unsigned char cont_head_relief[3][4], cont_head_relief_n[3];   /* 9 frames each, the last held */",
          "#define CONT_FALL_W 48",
          f"extern const ContPiece cont_fall[{len(fall_pieces)}];   /* the column over the picture's 128 lines, 3 pieces a row */",
          f"extern const ContPiece cont_splash[{len(splash_pieces) // 6}][6];",
          f"#define CONT_FALL_PALS {len(fall_pal)}",
          f"extern const unsigned short cont_fall_pal[{len(fall_pal)}][16];",
          "extern const ContPiece cont_portrait[3][6];",
          "extern const unsigned short cont_portrait_pal[3][16];",
          f"#define CONT_WATER_W {WW}", f"#define CONT_WATER_H {WH}",
          f"extern const unsigned short cont_water_code[{WW * WH}];   /* scroll2, rows of CONT_WATER_W, from the crest's top */",
          "extern const unsigned short cont_water_pal[16];",
          f"#define CONT_WATER_LINES {WROWS}",
          "extern const unsigned short cont_wall_code[2][4][12];   /* scroll3: the 240-pixel wall, the 360-pixel one */",
          "extern const unsigned char cont_wall_attr[2][4][12];",
          f"#define CONT_WALL_PALS {len(pals3)}",
          f"extern const unsigned short cont_wall_pal[{len(wall_pal)}];",
          f'#define CONT_FONT_CHARS "{font_chars}"',
          f"extern const unsigned short cont_font_code[{len(font_code)}];   /* top, bottom per character */",
          f"#define CONT_FONT_BLANK 0x{blank_code:04x}",
          "extern const unsigned short cont_word_continue[16];   /* CONTINUE kerned: 8 cells, top row then bottom */",
          f'#define CONT_OVER_CHARS "{over_chars}"',
          f"extern const unsigned short cont_over_code[{len(over_code)}];   /* 2 x 2 cells per character, row by row */",
          f"#define CONT_SC1_PAL {sc1_pal0}         /* scroll1 palettes: the continue font, GAME OVER (+ 1) */",
          "extern const unsigned short cont_sc1_pal[32];",
          f"#define CONT_SPR_END 0x{spr.next:04x}", f"#define CONT_SC2_END 0x{sc2.next:04x}",
          f"#define CONT_SC3_END 0x{sc3_next:04x}", f"#define CONT_SC1_END 0x{sc1_next:04x}",
          f"#define CONT_SC1_PAL_END {sc1_pal0 + 2}",
          "#endif"]
    C.append('#include "continue_assets.h"')

    def pieces_c(name, ps, dims=""):
        C.append(f"const ContPiece {name}{dims} = {{")
        for p in ps:
            C.append(f"    {{ {p[0]}, {p[1]}, 0x{p[2]:04x}, {p[3]}, 0 }},")
        C.append("};")
    pieces_c(f"cont_piece[{len(pieces_all)}]", pieces_all)
    arr("unsigned short", "cont_art_first", art_first)
    arr("unsigned short", "cont_art_w", art_w)
    C.append(f"const unsigned short cont_art_pal[{len(ARTS)}][{SETS}][{ART_PALS * 16}] = {{")
    for a in art_pal_words:
        C.append("    {" + ", ".join("{" + ", ".join(f"0x{w:04x}" for w in s) + "}" for s in a) + "},")
    C.append("};")
    arr("short", "cont_head_x", head_x)
    arr("short", "cont_head_y", head_y)
    arr("unsigned char", "cont_head_par", head_par)
    pieces_c(f"cont_head_piece[{len(head_pieces)}]", head_pieces)
    C.append("const unsigned short cont_head_first[3][2 * CONT_HEAD_CELS + 2] = {")
    for ch in range(3):
        n = len(cel_order[ch])
        f = head_first[ch]
        row = [f[i] for i in range(n)] + [f[n]] * (5 - n) + [f[n]] + [f[n + 1 + i] for i in range(n)] + [f[2 * n + 1]] * (5 - n) + [f[2 * n + 1]]
        C.append("    {" + ", ".join(str(v) for v in row) + "},")
    C.append("};")
    arr("unsigned char", "cont_head_cels", [len(cel_order[c]) for c in range(3)])
    C.append("const unsigned short cont_head_pal[3][3][16] = {")
    for ch in range(3):
        C.append("    {" + ", ".join("{" + ", ".join(f"0x{w:04x}" for w in head_pal[ch][v]) + "}" for v in range(SETS)) + "},")
    C.append("};")
    C.append("const unsigned char cont_head_idle[3][4] = {" + ", ".join("{" + ", ".join(str(v) for v in head_idle[c]) + "}" for c in range(3)) + "};")
    arr("unsigned char", "cont_head_idle_n", [len(head_idle[c]) for c in range(3)])
    C.append("const unsigned char cont_head_relief[3][4] = {" + ", ".join("{" + ", ".join(str(v) for v in head_relief[c]) + "}" for c in range(3)) + "};")
    arr("unsigned char", "cont_head_relief_n", [len(head_relief[c]) for c in range(3)])
    pieces_c(f"cont_fall[{len(fall_pieces)}]", fall_pieces)
    C.append(f"const ContPiece cont_splash[{len(splash_pieces) // 6}][6] = {{")
    for i in range(0, len(splash_pieces), 6):
        C.append("    {" + ", ".join(f"{{ {p[0]}, {p[1]}, 0x{p[2]:04x}, 0, 0 }}" for p in splash_pieces[i:i + 6]) + "},")
    C.append("};")
    C.append(f"const unsigned short cont_fall_pal[{len(fall_pal)}][16] = {{")
    for p in fall_pal:
        C.append("    {" + ", ".join(f"0x{w:04x}" for w in p) + "},")
    C.append("};")
    C.append("const ContPiece cont_portrait[3][6] = {")
    for ch in range(3):
        C.append("    {" + ", ".join(f"{{ {p[0]}, {p[1]}, 0x{p[2]:04x}, 0, 0 }}" for p in port_pieces[ch * 6:ch * 6 + 6]) + "},")
    C.append("};")
    C.append("const unsigned short cont_portrait_pal[3][16] = {" + ", ".join("{" + ", ".join(f"0x{w:04x}" for w in p) + "}" for p in port_pal) + "};")
    arr("unsigned short", "cont_water_code", [f"0x{c:04x}" for c in water_code], 15)
    arr("unsigned short", "cont_water_pal", [f"0x{w:04x}" for w in water_pal], 16)
    C.append("const unsigned short cont_wall_code[2][4][12] = {")
    for ph in range(2):
        C.append("    {" + ", ".join("{" + ", ".join(f"0x{c:04x}" for c in wall_code[ph * 48 + r * 12:ph * 48 + r * 12 + 12]) + "}" for r in range(4)) + "},")
    C.append("};")
    C.append("const unsigned char cont_wall_attr[2][4][12] = {")
    for ph in range(2):
        C.append("    {" + ", ".join("{" + ", ".join(str(c) for c in wall_attr[ph * 48 + r * 12:ph * 48 + r * 12 + 12]) + "}" for r in range(4)) + "},")
    C.append("};")
    arr("unsigned short", "cont_wall_pal", [f"0x{w:04x}" for w in wall_pal], 16)
    arr("unsigned short", "cont_font_code", [f"0x{c:04x}" for c in font_code], 12)
    arr("unsigned short", "cont_over_code", [f"0x{c:04x}" for c in over_code], 12)
    arr("unsigned short", "cont_word_continue", [f"0x{c:04x}" for c in word_code], 8)
    arr("unsigned short", "cont_sc1_pal", [f"0x{w:04x}" for p in sc1_pals for w in p], 16)
    open(os.path.join(out, "continue_assets.h"), "w").write("\n".join(H) + "\n")
    open(os.path.join(out, "continue_assets.c"), "w").write("/* Generated by tools/convert/build_continue.py from your own FF2 captures. */\n" + "\n".join(C) + "\n")
    open(os.path.join(out, "continue.log"), "w").write("\n".join(report) + "\n")
    print("\n".join(report))


if __name__ == "__main__":
    main()
