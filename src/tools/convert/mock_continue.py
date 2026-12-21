"""FF2's continue screen and arcade Final Fight's, side by side, and mock-ups
of the arcade edition's continue screen for 1-3 players (docs/re/continue.md).

usage: python3 -I mock_continue.py <ff2 rom> [<captures dir> [<out dir> [<ffight capture dir>]]]
         defaults: captures, out/compare, out (its ffight_cont_*/snap/ffight/)

Reads the Mesen captures of captures/record_continue.sh (cont_*: screenshots
and VRAM / CGRAM / OAM dumps) and the MAME captures of
tools/capture/ffight_continue.lua (out/ffight_cont_1p, _2p). Writes:
  ff2_continue.png    FF2's screens over time (1P and 2P continue screens,
                      the in-panel countdown, PLAYER SELECT, the grey GAME
                      OVER), then arcade Final Fight's (1P, the in-panel
                      count while the other plays, 2P, GAME OVER), native
                      pixels, each labelled with its frame;
  continue_mockups.png  the arcade edition at 4:3 (384 x 224 CPS-1 pixels
                      shown 4:3): FF2's 1P and 2P screens converted the way
                      the project converts (widened 1.5 times: screen column
                      X shows FF2 column 2X/3; colours as CPS-1's 4 bits),
                      and three layouts for three players built from FF2's
                      art, with players in their own colour sets.

The continue picture (FF2 $80:E006): BG1 holds the wall and the bodies (one
160 x 128 picture per scene: three one-player pictures, six two-player ones,
each character drawn left and right), the heads are sprites (sprite palettes
4 and 5, animated), the waterfalls sprites (palette 6), the rising water BG2,
the text BG3 (CONTINUE nn over each player, CREDIT n). A player's figure is
cut from a two-player picture: the left figure is columns 48-127, the right
one 128-207 (the centre waterfall covers 112-143).

Colour sets (select.h variants; build_palettes3.py's rule): the figure's
costume colours (by hue and saturation, COSTUME below; the wall, skin and
Maki's hair stay) turn so their mean hue is the set's: variant 0 FF2's
picture as it is; variant 1 the hue of FF2's second-player sprite colours
(Maki 212, Haggar 240, Carlos 26 degrees, from the ROM's palettes as
build_palettes3.py reads them); variant 2 build_palettes3.THIRD (Maki 135,
Haggar 315, Carlos white). Each pen keeps its offset from the mean hue, its
saturation and lightness (white: saturation 0.07, lightness 0.25 + 0.85 v).
FF2 itself never shows two players on one character, so it has no
second-player continue colours: these are derived.

Output stays outside git: it is made from the game ROM.
"""
import colorsys
import csv
import math
import os
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "re"))
from snes_ppu import decode_tile, draw_sprite, layer_params, oam_entries, palette, render_bg, window  # noqa: E402
import build_palettes3 as bp  # noqa: E402

NAMES = ("Maki", "Haggar", "Carlos")
LETTER = "mhc"
# costume colours of the continue art per character: (hue centre, half width, minimum saturation)
COSTUME = {0: (0, 14, 0.66), 1: (80, 20, 0.45), 2: (212, 22, 0.40)}
PIC_Y0, PIC_Y1 = 32, 160          # the picture's lines
LEFT, RIGHT = (48, 128), (128, 208)
FALL_2P = (112, 144)              # the two-player picture's waterfall columns
TEXT_Y0, TEXT_Y1 = 16, 32         # CONTINUE nn
W43, H43 = 597, 448               # 384 x 224 shown 4:3 (lines doubled)


# ---- captures ----

class Cap:
    def __init__(self, root, name):
        self.d = os.path.join(root, "cont_" + name)
        self.name = name
        self._regs = None

    def shot(self, rel):
        files = sorted(int(f[1:7]) for f in os.listdir(os.path.join(self.d, "shots")))
        n = min(files, key=lambda f: abs(f - rel))
        return Image.open(os.path.join(self.d, "shots", "f%06d.png" % n)).convert("RGB"), n

    def regs(self):
        if self._regs is None:
            with open(os.path.join(self.d, "video", "regs.tsv")) as f:
                self._regs = {int(r["rel"]): r for r in csv.DictReader(f, delimiter="\t")}
        return self._regs

    def dump(self, rel):
        p = os.path.join(self.d, "video", "f%06d" % rel)
        return tuple(open(p + ext, "rb").read() for ext in (".vram", ".cgram", ".oam")), self.regs()[rel]

    def sprites(self, rel, pal):
        (vram, cg, oam), R = self.dump(rel)
        img = Image.new("RGBA", (256, 256), (0, 0, 0, 0))
        for e in reversed([e for e in oam_entries(oam, int(R["oamMode"])) if e["pal"] == pal]):
            draw_sprite(img, e, vram, cg, int(R["oamBase"]), 0x1000)
        return img.crop((0, 0, 256, 224))

    def bg(self, rel, layer, bpp):
        (vram, cg, oam), R = self.dump(rel)
        q = layer_params(R, layer)
        full, _ = render_bg(vram, cg, q["map_word"], q["chr_word"], bpp, q["double_w"], q["double_h"])
        return window(full, q["hs"], q["vs"])

    def bg_palettes(self, rel, layer=0, bpp=4):
        """the BG palette number of each screen pixel (-1: transparent)"""
        (vram, cg, oam), R = self.dump(rel)
        q = layer_params(R, layer)
        tw, th = (64 if q["double_w"] else 32), (64 if q["double_h"] else 32)
        out = [[-1] * 256 for _ in range(224)]
        tiles = {}
        for y in range(224):
            sy = (q["vs"] + 1 + y) % (th * 8)
            for x in range(256):
                sx = (q["hs"] + x) % (tw * 8)
                tx, ty = sx // 8, sy // 8
                screen = (tx // 32) + (ty // 32) * (2 if q["double_w"] else 1)
                a = ((q["map_word"] + screen * 0x400 + (ty % 32) * 32 + (tx % 32)) * 2) & 0xFFFF
                e = vram[a] | (vram[a + 1] << 8)
                t = e & 0x3FF
                if t not in tiles:
                    tiles[t] = decode_tile(vram, q["chr_word"] * 2 + t * 8 * bpp, bpp)
                rows = tiles[t]
                c = rows[7 - sy % 8 if e & 0x8000 else sy % 8][7 - sx % 8 if e & 0x4000 else sx % 8]
                if c:
                    out[y][x] = (e >> 10) & 7
        return out

    def colours(self, rel):
        """every CGRAM colour of the dump (the BG palettes and sprite palettes 4, 5)"""
        (vram, cg, oam), R = self.dump(rel)
        pal = palette(cg)
        return [pal[i] for i in range(128)] + [pal[128 + 16 * p + i] for p in (4, 5) for i in range(16)]


# ---- colour sets ----

def hsv(c):
    return colorsys.rgb_to_hsv(*(x / 255 for x in c))


def is_costume(col, ch):
    h, s, v = hsv(col)
    centre, half, smin = COSTUME[ch]
    return s >= smin and v > 0.15 and bp.hue_dist(h, centre / 360) * 360 <= half


def mean_hue(cols):
    x = y = 0.0
    for c in cols:
        h, s, _ = hsv(c)
        x += s * math.cos(2 * math.pi * h)
        y += s * math.sin(2 * math.pi * h)
    return (math.atan2(y, x) / (2 * math.pi)) % 1.0


def set_hues(rom):
    """variant 1's costume hue per character: FF2's second-player sprite colours"""
    ids = [rom[bp.lorom(0x82E814 + c)] for c in range(6)]
    out = {}
    for c in range(3):
        p0, p1 = bp.rom_palette(rom, ids[c]), bp.rom_palette(rom, ids[c + 3])
        out[c] = bp.mean_hue(p1, bp.costume(p0, p1))
    return out


def variant_map(cols, ch, variant, hue1):
    """{FF2 colour: colour in the set} for a figure's costume colours"""
    cost = sorted({c for c in cols if is_costume(c, ch)})
    if variant == 0 or not cost:
        return {}
    m = mean_hue(cost)
    out = {}
    for c in cost:
        h, s, v = hsv(c)
        if variant == 1:
            look = ("hue", hue1[ch] * 360)
        else:
            look = bp.THIRD[ch]
        if look[0] == "hue":
            nh, ns, nv = (h - m + look[1] / 360) % 1, s, v
        else:
            nh, ns, nv = h, 0.07, min(1.0, 0.25 + 0.85 * v)
        r, g, b = colorsys.hsv_to_rgb(nh, ns, nv)
        out[c] = (round(r * 255), round(g * 255), round(b * 255))
    return out


def recolour(img, box, mapping):
    if not mapping:
        return img
    img = img.copy()
    px = img.load()
    for y in range(box[1], box[3]):
        for x in range(box[0], box[2]):
            c = px[x, y][:3]
            if c in mapping:
                px[x, y] = mapping[c] + px[x, y][3:]
    return img


def costume_mask(img, bgpal, head, ch, min_part=16):
    """the figure's costume pixels {(x, y)}: in the body (BG1) only pixels of the
    figure's own palettes (the wall's palette, the one at the picture's top
    left, also holds the arms and the rope over the hands), in the head sprite
    any; by colour (is_costume); parts of fewer than min_part pixels, and parts
    only in the head, left out (Carlos's blue eyes, Maki's hair tie and a red
    lock of her hair); the darkest costume colour only next to a lighter one
    (Maki's dress shadow is also her arms' outline). An automatic rule for the
    mock-ups: the asset build needs the costume pixels marked once by hand."""
    px = img.load()
    W, H = img.size
    wall = bgpal[2][2]
    cand = set()
    for y in range(H):
        for x in range(W):
            if (head[y][x] or bgpal[y][x] not in (-1, wall)) and is_costume(px[x, y][:3], ch):
                cand.add((x, y))
    dark = min((hsv(px[p][:3])[2] for p in cand), default=0)
    lighter = {p for p in cand if hsv(px[p][:3])[2] > dark}
    cand = {p for p in cand if p in lighter or
            any((p[0] + dx, p[1] + dy) in lighter for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)))}
    out, seen = set(), set()
    for p in cand:
        if p in seen:
            continue
        part, todo = [], [p]
        seen.add(p)
        while todo:
            q = todo.pop()
            part.append(q)
            for dx in (-1, 0, 1):
                for dy in (-1, 0, 1):
                    r = (q[0] + dx, q[1] + dy)
                    if r in cand and r not in seen:
                        seen.add(r)
                        todo.append(r)
        if len(part) >= min_part and any(not head[q[1]][q[0]] for q in part):
            out.update(part)
    return out


# ---- conversion ----

def widen(img):
    out = Image.new(img.mode, (img.width * 3 // 2, img.height))
    for X in range(out.width):
        out.paste(img.crop((2 * X // 3, 0, 2 * X // 3 + 1, img.height)), (X, 0))
    return out


QUANT = [(i >> 4) * 17 for i in range(256)] * 3


def cps(img):
    """colours as CPS-1 shows them (4 bits a component)"""
    if img.mode == "RGBA":
        r, g, b, a = img.split()
        return Image.merge("RGBA", (*Image.merge("RGB", (r, g, b)).point(QUANT).split(), a))
    return img.point(QUANT)


def to43(img):
    return img.resize((W43, H43), Image.NEAREST)


# ---- the parts of FF2's screen ----

class Parts:
    """figures (left / right art per character, from the two-player pictures),
    the waterfall, the texts, from the captures"""

    def __init__(self, root, rom):
        self.root = root
        self.hue1 = set_hues(rom)
        self.drel = 360               # the dumps a second and a half into the countdown
        self.fig = {}
        # each figure from a picture whose other figure keeps out of its half
        # (Haggar's raised fist reaches over the middle; his own is cut at it),
        # later pictures replacing earlier ones: Maki left from mc, Haggar right
        # from mh, Haggar left from hm, Maki right and Carlos left from cm,
        # Carlos right from mc
        for scene in ("mh", "hm", "cm", "mc"):
            p1, p2 = LETTER.index(scene[0]), LETTER.index(scene[1])
            cap = Cap(root, "scene_" + scene)
            # BG1 (wall and bodies) and the heads (sprite palettes 4, 5): the
            # whole figure, also the columns the waterfall covers on screen
            img = Image.new("RGBA", (256, 224), (0, 0, 0, 255))
            heads = [cap.sprites(self.drel, 4), cap.sprites(self.drel, 5)]
            for part in [cap.bg(self.drel, 0, 4)] + heads:
                img.alpha_composite(part)
            bgpal = cap.bg_palettes(self.drel)
            head = [[any(h.getpixel((x, y))[3] for h in heads) for x in range(256)] for y in range(224)]
            for ch, (x0, x1), side in ((p1, LEFT, "L"), (p2, RIGHT, "R")):
                crop = img.crop((x0, PIC_Y0, x1, PIC_Y1))
                mask = costume_mask(crop, [r[x0:x1] for r in bgpal[PIC_Y0:PIC_Y1]],
                                    [r[x0:x1] for r in head[PIC_Y0:PIC_Y1]], ch)
                self.fig[(ch, side)] = (crop, mask)
        cap = Cap(root, "scene_mh")
        self.fall = cap.sprites(self.drel, 6).crop((FALL_2P[0], PIC_Y0, FALL_2P[1], PIC_Y1))
        # CONTINUE nn texts by digit, from the one-player countdown (10 at 1650, n at 1697 + (9 - n) * 60 + 30)
        one = Cap(root, "1p")
        self.text = {}
        for n in range(11):
            rel = 1650 if n == 10 else 1697 + (9 - n) * 60 + 30
            img, _ = one.shot(rel)
            self.text[n] = img.crop((8, TEXT_Y0, 96, TEXT_Y1))
        img, _ = one.shot(1720)
        self.credit = img.crop((184, 198, 248, 210))
        sel = Cap(root, "1p_change")
        img, _ = sel.shot(300)        # PLAYER SELECT 4, Haggar's portrait
        self.select = img.crop((8, TEXT_Y0, 152, TEXT_Y1))
        self.portrait = img.crop((8, 32, 40, 64))

    def figure(self, ch, side, variant):
        img, mask = self.fig[(ch, side)]
        px = img.load()
        cols = {px[x, y][:3] for (x, y) in mask}
        mapping = variant_map(cols, ch, variant, self.hue1)
        if not mapping:
            return img
        img = img.copy()
        px = img.load()
        for (x, y) in mask:
            px[x, y] = mapping[px[x, y][:3]] + px[x, y][3:]
        return img


def text_on(img, part, x, y):
    """an unwidened text part (FF2 pixels) at CPS-1 position x, y (black ground left out)"""
    p = part.convert("RGBA")
    px = p.load()
    for yy in range(p.height):
        for xx in range(p.width):
            if px[xx, yy][:3] == (0, 0, 0):
                px[xx, yy] = (0, 0, 0, 0)
    img.alpha_composite(cps(p), (x, y))


def ff2_screen(parts, players, counts):
    """FF2's own layout (1 or 2 players), widened: players = [(character, variant)]"""
    snes = Image.new("RGBA", (256, 224), (0, 0, 0, 255))
    if len(players) == 1:
        ch, v = players[0]
        cap = Cap(parts.root, "scene_" + LETTER[ch])
        img, _ = cap.shot(220)
        img = recolour(img, (48, PIC_Y0, 208, PIC_Y1),
                       variant_map(cap.colours(160), ch, v, parts.hue1))
        snes.paste(img, (0, 0))
    else:
        (a, va), (b, vb) = players
        snes.paste(parts.figure(a, "L", va), (LEFT[0], PIC_Y0))
        snes.paste(parts.figure(b, "R", vb), (RIGHT[0], PIC_Y0))
        snes.alpha_composite(parts.fall, (FALL_2P[0], PIC_Y0))
        snes.paste(Image.new("RGBA", (256, PIC_Y0), (0, 0, 0, 255)), (0, 0))
        snes.paste(parts.text[counts[0]], (8, TEXT_Y0))
        snes.paste(parts.text[counts[1]], (168, TEXT_Y0))
        snes.paste(parts.credit, (184, 198))
    if len(players) == 1:
        snes.paste(parts.text[counts[0]], (8, TEXT_Y0))
    return cps(widen(snes))


def three_screen(parts, layout, players, counts, select=None):
    """a three-player layout in CPS-1 pixels: players = [(character, variant)] x 3"""
    img = Image.new("RGBA", (384, 224), (0, 0, 0, 255))
    sides = ("L", "R", "L")
    if layout in ("A", "B"):
        # FF2 pixels widened: A three figures edge to edge with waterfalls at the
        # joins (240 FF2 columns: 360 CPS-1); B each figure cut to its 72 middle
        # columns in a frame of its own, 12 CPS-1 columns apart, no waterfalls between
        snes = Image.new("RGBA", (256, 224), (0, 0, 0, 255))
        if layout == "A":
            x0 = 8
            for k, (ch, v) in enumerate(players):
                snes.paste(parts.figure(ch, sides[k], v), (x0 + 80 * k, PIC_Y0))
            for j in (x0 + 80, x0 + 160):
                snes.alpha_composite(parts.fall, (j - 16, PIC_Y0))
            pic = cps(widen(snes))
            centres = [round((x0 + 80 * k + 40) * 1.5) for k in range(3)]
        else:
            pic = Image.new("RGBA", (384, 224), (0, 0, 0, 255))
            centres = []
            for k, (ch, v) in enumerate(players):
                f = parts.figure(ch, sides[k], v)
                w = cps(widen(f.crop((4, 0, 76, f.height)).convert("RGBA")))
                x = 6 + k * (108 + 12)
                pic.paste(w, (x, PIC_Y0))
                d = ImageDraw.Draw(pic)
                d.rectangle((x - 2, PIC_Y0 - 2, x + w.width + 1, PIC_Y1 + 1), outline=(140, 120, 80, 255))
                centres.append(x + w.width // 2)
        img.alpha_composite(pic)
    else:
        # C: FF2 pixels, not widened (the 3-player HUD's rule): three figures with a
        # waterfall between each two (not over them), 304 CPS-1 columns, centred
        x0, step = 40, 112
        for k, (ch, v) in enumerate(players):
            img.paste(cps(parts.figure(ch, sides[k], v).convert("RGBA")), (x0 + step * k, PIC_Y0))
        for j in (x0 + 80, x0 + 80 + step):
            img.alpha_composite(cps(parts.fall), (j, PIC_Y0))
        centres = [x0 + step * k + 40 for k in range(3)]
    for k in range(3):
        if select is not None and select == k:
            text_on(img, parts.select.crop((0, 0, 120, 16)), centres[k] - 60, TEXT_Y0)
            img.alpha_composite(cps(parts.portrait.convert("RGBA")), (centres[k] - 16, PIC_Y0 + 4))
        else:
            text_on(img, parts.text[counts[k]], centres[k] - 44, TEXT_Y0)
    text_on(img, parts.credit, 384 - 72, 198)
    return img


# ---- the sheets ----

def label(img, text, colour=(255, 255, 0)):
    out = Image.new("RGB", (img.width, img.height + 14), (24, 24, 24))
    out.paste(img.convert("RGB"), (0, 14))
    ImageDraw.Draw(out).text((3, 1), text, fill=colour)
    return out


def grid(cells, cols, gap=6, title=None):
    w = max(c.width for c in cells)
    h = max(c.height for c in cells)
    rows = (len(cells) + cols - 1) // cols
    top = 20 if title else 0
    out = Image.new("RGB", (cols * w + (cols + 1) * gap, top + rows * h + (rows + 1) * gap), (12, 12, 12))
    if title:
        ImageDraw.Draw(out).text((gap, 4), title, fill=(255, 255, 255))
    for i, c in enumerate(cells):
        out.paste(c, (gap + (i % cols) * (w + gap), top + gap + (i // cols) * (h + gap)))
    return out


def ff2_sheet(root, ffight, path, hud):
    rows = []
    seq = [("1p", 1570, "1P: last life lost, the area fades (61 frames)"),
           ("1p", 1650, "1P continue: 10 (rel 1641)"), ("1p", 1940, "5: the water rises"),
           ("1p", 2260, "0"), ("1p", 2360, "count out: grey fade"), ("1p", 2500, "GAME OVER")]
    rows.append([label(Cap(root, c).shot(r)[0], "%s f%d  %s" % (c, Cap(root, c).shot(r)[1], t)) for c, r, t in seq])
    seq = [("1p_change", 210, "button: PLAYER SELECT 5"), ("1p_change", 300, "right: Haggar"),
           ("1p_change", 360, "right: Carlos"), ("2p", 1700, "2P: both out, 10, 10"),
           ("2p", 2200, "2P: 2, 2"), ("2p", 2480, "2P GAME OVER")]
    rows.append([label(Cap(root, c).shot(r)[0], "%s f%d  %s" % (c, Cap(root, c).shot(r)[1], t)) for c, r, t in seq])
    seq = [("2p_one", hud[0], "2P, player 2 out: CONTINUE in its panel"), ("2p_one", hud[1], "GAME OVER in the panel"),
           ("2p_one_start", 260, "Start: PLAYER SELECT in the panel"),
           ("2p_stagger", 250, "player 1 falls while 2 counts (02)"),
           ("2p_stagger", 400, "both out: both restart at 10"), ("scene_mc", 400, "pair picture Maki | Carlos")]
    cells = []
    for c, r, t in seq:
        img, n = Cap(root, c).shot(r)
        cells.append(label(img, "%s f%d  %s" % (c, n, t)))
    rows.append(cells)
    out_rows = [grid(r, 6) for r in rows]
    if ffight:
        ff = []
        for run, frame, t in (("1p", 8420, "Final Fight 1P: CONTINUE 8 (75 frames a count)"),
                              ("1p", 9188, "count out: grey"), ("1p", 9300, "GAME OVER"),
                              ("2p", 10248, "2P: player 2's CONTINUE 9 in its panel"),
                              ("2p", 10560, "both out: two figures, own counts")):
            d = os.path.join(ffight, "ffight_cont_" + run, "snap", "ffight")
            files = sorted(int(f[1:7]) for f in os.listdir(d))
            n = min(files, key=lambda f: abs(f - frame))
            ff.append(label(Image.open(os.path.join(d, "f%06d.png" % n)).convert("RGB"), "ffight %s f%d  %s" % (run, n, t)))
        out_rows.append(grid(ff, 5))
    W = max(r.width for r in out_rows)
    out = Image.new("RGB", (W, sum(r.height for r in out_rows) + 24), (12, 12, 12))
    ImageDraw.Draw(out).text((6, 6), "FF2 (SNES, Mesen) continue / game over, then arcade Final Fight (MAME ffight) "
                             "for reference; native pixels", fill=(255, 255, 255))
    y = 24
    for r in out_rows:
        out.paste(r, (0, y))
        y += r.height
    out.save(path)


def mock_sheet(parts, path):
    M, H, C = 0, 1, 2
    cells = [
        label(to43(ff2_screen(parts, [(M, 0)], [9])), "1 player: FF2's 1P screen, widened (Maki, FF2 colours)"),
        label(to43(ff2_screen(parts, [(H, 0), (M, 0)], [9, 6])), "2 players: FF2's 2P screen, widened (Haggar | Maki)"),
        label(to43(ff2_screen(parts, [(M, 0), (M, 1)], [7, 3])),
              "2 players, one character: Maki left art + right art, sets 0 / 1"),
        label(to43(three_screen(parts, "A", [(M, 0), (M, 1), (M, 2)], [9, 6, 3])),
              "3P option A: one picture, 3 figures + 2 waterfalls, widened (360 px)"),
        label(to43(three_screen(parts, "B", [(M, 0), (M, 1), (M, 2)], [9, 6, 3])),
              "3P option B: three framed panels, figures cut to 72 px, widened"),
        label(to43(three_screen(parts, "C", [(M, 0), (M, 1), (M, 2)], [9, 6, 3])),
              "3P option C: FF2 pixels unwidened (the 3P HUD rule), 304 px"),
        label(to43(three_screen(parts, "A", [(H, 0), (C, 2), (M, 1)], [8, 10, 4], select=1)),
              "A: Haggar, Carlos (white set, PLAYER SELECT), Maki (blue set)"),
        label(to43(three_screen(parts, "B", [(H, 0), (C, 2), (M, 1)], [8, 10, 4], select=1)),
              "B: the same players"),
        label(to43(three_screen(parts, "C", [(H, 0), (C, 2), (M, 1)], [8, 10, 4], select=1)),
              "C: the same players"),
    ]
    grid(cells, 3, title="FF2 Arcade Edition continue screen mock-ups (384 x 224 CPS-1 pixels shown 4:3; "
         "FF2's art, CPS-1 4-bit colours; one credit pool: CREDIT once)").save(path)


def main():
    args = sys.argv[1:]
    rom = open(args[0], "rb").read()
    root = args[1] if len(args) > 1 else "captures"
    out = args[2] if len(args) > 2 else "out/compare"
    ffight = args[3] if len(args) > 3 else "out"
    os.makedirs(out, exist_ok=True)
    parts = Parts(root, rom)
    for c in range(3):
        for side in "LR":
            img, mask = parts.fig[(c, side)]
            cost = sorted({img.getpixel(p)[:3] for p in mask})
            print(f"{NAMES[c]} {side}: {len(mask)} costume pixels in {len(cost)} colours, mean hue "
                  f"{mean_hue(cost) * 360:.0f}; set 1 hue {parts.hue1[c] * 360:.0f}, set 2 {bp.THIRD[c]}")
    mock_sheet(parts, os.path.join(out, "continue_mockups.png"))
    ff2_sheet(root, ffight if os.path.isdir(os.path.join(ffight, "ffight_cont_1p")) else None,
              os.path.join(out, "ff2_continue.png"), hud_frames(Cap(root, "2p_one")))


def hud_frames(cap):
    """2p_one: a frame of player 2's in-panel countdown and one of its panel GAME OVER (log.tsv +AB)"""
    rows = list(csv.DictReader(open(os.path.join(cap.d, "log.tsv")), delimiter="\t"))
    cont = [int(r["rel"]) for r in rows if r["p2_ab"] == "2" and r["p2_05"] == "4"]
    over = [int(r["rel"]) for r in rows if r["p2_ab"] == "1"]
    return [cont[len(cont) // 2] if cont else 0, over[len(over) // 2] if over else 0]


if __name__ == "__main__":
    main()
