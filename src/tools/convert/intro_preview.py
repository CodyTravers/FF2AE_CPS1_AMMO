"""build_intro.py --preview: the intro's event script played by a Python model of the
runtime (game/sandbox/main.c, intro_*), frames drawn the way CPS-1 draws them (layer order,
scroll, 15 transparent, brightness as pal_level).

Writes <dir>/fNNNNNN.png (384 x 224) for each key frame and <dir>/sheet.png (the model's
frames, two a row, at 4:3)."""
import os
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

KEY = [500, 800, 1004, 1120, 1300, 1400, 1700, 2100, 2412, 2860, 3300, 3800, 4000, 4008, 4300, 5000, 5870, 6100,
       6432, 6540, 6600]


def word_rgb(w, level):
    def s(n):
        return ((n * level * 2 + 15) // 30) * 17
    return (s((w >> 8) & 15), s((w >> 4) & 15), s(w & 15))


class Model:
    def __init__(self, gfx, S):
        import build_intro as bi
        self.bi = bi
        self.gfx, self.S = gfx, S
        self.ev = sorted(S.ev, key=lambda e: (e[0], e[1]))
        self.i = 0
        self.maps = {1: {}, 2: {}, 3: {}}
        self.sx = {1: 0, 2: 0, 3: 0}
        self.sy = {1: 0, 2: 0, 3: 0}
        self.order = ("sc3", "sc2", "spr", "sc1")
        self.pal = [[[0] * 16 for _ in range(32)] for _ in range(4)]
        self.level = 15
        self.spr = {}

    def run_to(self, f):
        bi = self.bi
        OP = bi.OP
        while self.i < len(self.ev) and self.ev[self.i][0] <= f:
            t, _, op, a, b = self.ev[self.i]
            self.i += 1
            if op == OP["BRIGHT"]:
                self.level = a
            elif op == OP["LAYERS"]:
                names = {0: "spr", 1: "sc1", 2: "sc2", 3: "sc3"}
                self.order = tuple(names[(b >> s) & 3] for s in (6, 8, 10, 12))
            elif op == OP["RECT"]:
                region, c0, r0, w, h, lst = self.S.rects[b]
                rid = bi.REGION_ID[region]
                k = 0
                for c in range(c0, c0 + w):
                    for r in range(r0, r0 + h):
                        self.maps[rid][(c, r)] = lst[k] if lst else (bi.BLANK[region], 0)
                        k += 1
            elif op == OP["PATCH"]:
                for region, c, r, code, attr in self.S.patches[b]:
                    self.maps[bi.REGION_ID[region]][(c, r)] = (code, attr)
            elif op == OP["SX"]:
                self.sx[a] = b
            elif op == OP["SY"]:
                self.sy[a] = b
            elif op == OP["PAL"]:
                self.pal[a >> 5][a & 31] = list(self.S.pals[b])
            elif op == OP["SEPIA"]:
                page, slot, n, cfirst, sfirst = self.S.sepia[b]
                for i in range(n):
                    cw, sw = self.S.pals[cfirst + i], self.S.pals[sfirst + i]
                    out = []
                    for x, y in zip(cw, sw):
                        v = 0xF000
                        for sh in (8, 4, 0):
                            p, q = (x >> sh) & 15, (y >> sh) & 15
                            v |= ((p * (16 - a) + q * a) >> 4) << sh
                        out.append(v if x or y else 0)
                    self.pal[page][slot + i] = out
            elif op == OP["TEXT"]:
                for row, col, code, attr in self.S.text[b:b + a]:
                    for rr in (row, row + 32):
                        self.maps[1][(col + bi.TEXT_COL0, rr)] = (code, attr)
            elif op == OP["SPR"]:
                if b == 0xFFFF:
                    self.spr.pop(a, None)
                else:
                    self.spr[a] = self.S.cels[b]

    def pens(self, region, code):
        p = self.gfx.pens.get((region, code))
        return p

    def draw(self):
        bi = self.bi
        img = Image.new("RGB", (384, 224), (0, 0, 0))
        px = img.load()
        for name in self.order:
            if name == "spr":
                for slot in sorted(self.spr, reverse=True):
                    for x, y, code, attr in self.spr[slot]:
                        p = self.pens("spr", code)
                        if p is None:
                            continue
                        pal = self.pal[0][attr & 31]
                        for j in range(16):
                            for i in range(16):
                                c = p[j][i]
                                if c != 15 and 0 <= x + i < 384 and 0 <= y + j < 224:
                                    px[x + i, y + j] = word_rgb(pal[c], self.level)
                continue
            rid = bi.REGION_ID[name]
            dim = {1: 8, 2: 16, 3: 32}[rid]
            page = rid
            size = 64 * dim
            sx, sy = self.sx[rid], self.sy[rid]
            region = name
            for y in range(224):
                Y = (y + sy + 16) % size
                for X in range(384):
                    XX = (X + sx + 64) % size
                    cell = self.maps[rid].get((XX // dim, Y // dim))
                    if not cell:
                        continue
                    code, attr = cell
                    p = self.pens(region, code)
                    if p is None:
                        continue
                    i, j = XX % dim, Y % dim
                    if attr & 0x20:
                        i = dim - 1 - i
                    if attr & 0x40:
                        j = dim - 1 - j
                    c = p[j][i]
                    if c != 15:
                        px[X, y] = word_rgb(self.pal[page][attr & 31][c], self.level)
        return img


def run(cap, gfx, S, outdir, assets):
    os.makedirs(outdir, exist_ok=True)
    m = Model(gfx, S)
    items = []
    for f in KEY:
        m.run_to(f)
        im = m.draw()
        im.save(os.path.join(outdir, f"f{f:06d}.png"))
        items.append((f, im))
    W, Hh = 448, 336
    sheet = Image.new("RGB", (2 * (W + 8), ((len(items) + 1) // 2) * (Hh + 20)), (24, 24, 24))
    d = ImageDraw.Draw(sheet)
    for k, (f, im) in enumerate(items):
        x0 = (k % 2) * (W + 8)
        y0 = (k // 2) * (Hh + 20)
        sheet.paste(im.resize((W, Hh), Image.NEAREST), (x0, y0 + 18))
        d.text((x0 + 4, y0 + 3), f"FF2 frame {f}: CPS-1 model of the event script", fill=(255, 255, 255))
    sheet.save(os.path.join(outdir, "sheet.png"))
    print(f"preview: {len(items)} frames in {outdir}")
