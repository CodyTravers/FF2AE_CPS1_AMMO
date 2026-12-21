"""The continue screen's wall, waterfalls, splash and water drawn on the host from an asset folder, as
game/sandbox/main.c draws them, and checked at every water level of the three layouts.

usage: python3 -I cont_water_check.py <assets dir> [--old] [--png <dir>]

--old draws the waterfalls and water of continue_assets.h (the column on the 16-line grid from the
picture's top, the water every other pixel), else those of contwater_assets.h (build_cont_water.py).
For each layout (1-3 players), water level 0..CS_WATER_RISE and splash cel, a frame fails when
  - a pixel of a waterfall's column shows at or under the water's top line in its screen column
    (through the water's every-other-pixel body), or
  - a column pixel lies right over a wall or backdrop pixel along 8 or more neighbouring screen
    columns where the water there is not opaque (a straight edge seen through the water). The
    splash's own edges are FF2's art (its third cel's last line is 10 pixels of the 32 x 32 cel), or
  - a water pixel lies right of the wall's right end.
--png writes each layout at water levels 0, 20, 40, 60, 80 (384 x 224, x2) and a strip of the
foot's region over every 4th level.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from cps1_board import board  # noqa: E402

B = board()
CS_PIC_Y, CS_WATER_START, CS_WATER_RISE, PIC_END = 32, 164, 80, 160
LAYOUT = {1: (72, (84, 252)), 2: (72, (168,)), 3: (12, (108, 228))}   # scroll2 / scroll3 x, waterfalls' x
BACK, WALL, COL, SPLASH = 0, 1, 2, 3


def unpack8(b4):
    return [sum(((b4[p] >> (7 - x)) & 1) << p for p in range(4)) for x in range(8)]


def body(text, name):
    i = text.index(name)
    j = text.index("{", i)
    depth = 0
    for k in range(j, len(text)):
        depth += {"{": 1, "}": -1}.get(text[k], 0)
        if depth == 0:
            return text[j:k + 1]


def nums(text, name):
    return [int(v, 0) for v in re.findall(r"-?0x[0-9a-fA-F]+|-?\d+", body(text, name))]


class Assets:
    def __init__(self, d, old):
        self.gfx = open(os.path.join(d, "gfx.bin"), "rb").read()
        c = open(os.path.join(d, "continue_assets.c")).read()
        self.wall_code, self.wall_pal = nums(c, "cont_wall_code["), nums(c, "cont_wall_pal[")
        self.fall_pal = nums(c, "cont_fall_pal[")
        self.old = old
        if old:
            v = nums(c, "cont_fall[")
            self.fall = [tuple(v[i:i + 5]) for i in range(0, len(v), 5)]
            self.water_code, self.water_pal = nums(c, "cont_water_code["), nums(c, "cont_water_pal[")
            self.water_end = None
        else:
            h = open(os.path.join(d, "contwater_assets.h")).read()
            self.foot = int(re.search(r"#define CONTW_FOOT (\d+)", h).group(1))
            self.black = int(re.search(r"#define CONTW_BLACK (0x[0-9a-f]+)", h).group(1), 16)
            v = nums(h, "contw_fall[")
            self.rows = [v[i:i + 3] for i in range(0, len(v), 3)]
            self.splash_n = nums(h, "contw_splash_n[")
            v = nums(h, "contw_splash[")
            self.splash = [[tuple(v[(s * 6 + p) * 3:(s * 6 + p) * 3 + 3]) for p in range(self.splash_n[s])] for s in range(3)]
            self.water_code, self.water_pal = nums(h, "contw_water_code["), nums(h, "contw_water_pal[")
            self.water_end = nums(h, "contw_water_end[") if "contw_water_end[" in h else None
        self._t = {}

    def tile(self, layer, code):
        if (layer, code) not in self._t:
            o = B.gfx_offset(layer, code)
            if layer == "sc3":
                u = self.gfx[o:o + 512]
                t = [sum((unpack8(u[y * 16 + 4 * q:y * 16 + 4 * q + 4]) for q in range(4)), []) for y in range(32)]
            else:
                u = self.gfx[o:o + 128]
                t = [unpack8(u[y * 8:y * 8 + 4]) + unpack8(u[y * 8 + 4:y * 8 + 8]) for y in range(16)]
            self._t[(layer, code)] = t
        return self._t[(layer, code)]

    def sprites(self, falls, wl, cel):
        """the waterfalls' sprite list (x, y, code, tag), entry 0 on top, as cs_sprites puts them"""
        out = []
        for x in falls:
            if self.old:
                r = 0
                while r < 8 and CS_PIC_Y + 16 * r < wl:
                    out += [(x + dx, CS_PIC_Y + dy, code, COL) for dx, dy, code, _, _ in self.fall[r * 3:r * 3 + 3]]
                    r += 1
                continue
            b = wl + self.foot + 1
            y, k, col = b - 16, 0, []
            while y > CS_PIC_Y - 16:
                if y < PIC_END:
                    col += [(x + 16 * i, y, self.rows[k][i], COL) for i in range(3)]
                y -= 16
                k = k + 1 if k < 4 else 0
            if y + 16 < CS_PIC_Y:
                out += [(x + 16 * i, CS_PIC_Y - 16, self.black, BACK) for i in range(3)]
            out += col
            if b < PIC_END:
                out += [(x + dx, b + dy, code, SPLASH) for dx, dy, code in self.splash[cel]]
        return out


def rgb(w):
    return tuple(((w >> s) & 15) * 17 for s in (8, 4, 0))


def frame(A, n, water, cel=0, pal=0):
    """-> colours, the tag under the water, the water's opacity, the water's top line, the water's pixels (384 x 224)"""
    W, H = 384, 224
    col = [[(0, 0, 0)] * W for _ in range(H)]
    tag = [[BACK] * W for _ in range(H)]
    wat = [[0] * W for _ in range(H)]
    x0, falls = LAYOUT[n]
    wc = A.wall_code[(n == 3) * 48:(n == 3) * 48 + 48]
    for r in range(4):
        for c in range(12):
            t = A.tile("sc3", wc[r * 12 + c])
            for y in range(32):
                for x in range(32):
                    X, Y = x0 + 32 * c + x, CS_PIC_Y + 32 * r + y
                    if t[y][x] != 15 and X < W:
                        col[Y][X], tag[Y][X] = rgb(A.wall_pal[t[y][x]]), WALL
    wl = CS_WATER_START - water
    fp = A.fall_pal[pal * 16:pal * 16 + 16]
    for x, y, code, tg in reversed(A.sprites(falls, wl, cel)):
        t = A.tile("spr", code)
        for yy in range(16):
            for xx in range(16):
                X, Y = x + xx, y + yy
                if t[yy][xx] != 15 and 0 <= X < W and 0 <= Y < H:
                    col[Y][X], tag[Y][X] = rgb(fp[t[yy][xx]]), tg
    rows = max(1, min(8, (176 - wl + 15) >> 4))
    for r in range(rows):
        for c in range(23 if n == 3 else 15):
            code = A.water_end[r] if c == 22 and A.water_end else A.water_code[r * 15 + c % 15]
            t = A.tile("sc2", code)
            for yy in range(16):
                for xx in range(16):
                    X, Y = x0 + 16 * c + xx, wl + 16 * r + yy
                    if t[yy][xx] != 15 and X < W and 0 <= Y < H:
                        col[Y][X] = rgb(A.water_pal[t[yy][xx]])
                        wat[Y][X] = 1
    for Y in range(PIC_END, H):                  # scroll1's black rows under the picture
        for X in range(W):
            col[Y][X], tag[Y][X], wat[Y][X] = (0, 0, 0), BACK, 0
    # the water's opacity: a pixel the water covers whose row neighbours it also covers (not the checkerboard)
    opaque = [[wat[Y][X] and (X == 0 or wat[Y][X - 1]) and (X == W - 1 or wat[Y][X + 1]) for X in range(W)] for Y in range(H)]
    return col, tag, opaque, wl, wat


def faults(A, n, water, cel):
    col, tag, opaque, wl, wat = frame(A, n, water, cel)
    x0, falls = LAYOUT[n]
    out = []
    wall_end = x0 + (360 if n == 3 else 240)
    if any(wat[Y][X] for Y in range(CS_PIC_Y, PIC_END) for X in range(wall_end, 384)):
        out.append(("water past the wall's right end", wall_end, wl))
    for fx in falls:
        for X in range(fx, fx + 48):
            wtop = next((Y for Y in range(max(wl, 0), PIC_END) if wat[Y][X]), PIC_END)
            for Y in range(max(wtop, CS_PIC_Y), PIC_END):
                if tag[Y][X] == COL and not wat[Y][X]:
                    out.append(("column under the water", X, Y))
                    break
        for Y in range(CS_PIC_Y, PIC_END - 1):
            run = 0
            for X in range(fx - 1, fx + 49):
                e = tag[Y][X] == COL and tag[Y + 1][X] in (WALL, BACK) and not (opaque[Y][X] and opaque[Y + 1][X])
                run = run + 1 if e else 0
                if run >= 8:
                    out.append(("straight edge", X, Y))
                    break
    return out


def save(col, path, scale=2):
    from PIL import Image
    im = Image.new("RGB", (len(col[0]), len(col)))
    im.putdata([c for row in col for c in row])
    im.resize((im.width * scale, im.height * scale), Image.NEAREST).save(path)
    return im


def main():
    args = sys.argv[1:]
    old = "--old" in args
    if old:
        args.remove("--old")
    png = None
    if "--png" in args:
        i = args.index("--png")
        png = args[i + 1]
        del args[i:i + 2]
    A = Assets(args[0], old)
    bad = 0
    for n in (1, 2, 3):
        nb = 0
        for water in range(CS_WATER_RISE + 1):
            for cel in range(1 if old else 3):
                f = faults(A, n, water, cel)
                if f:
                    nb += 1
                    if nb <= 3:
                        print(f"{n} players, water {water}, cel {cel}: {f[:3]}")
        frames = (CS_WATER_RISE + 1) * (1 if old else 3)
        print(f"{n} players: {nb} of {frames} frames fail")
        bad += nb
    if png:
        from PIL import Image
        os.makedirs(png, exist_ok=True)
        for n in (1, 2, 3):
            for water in (0, 20, 40, 60, 80):
                save(frame(A, n, water)[0], os.path.join(png, f"{n}p_w{water:02d}.png"))
            strip = []
            for water in range(0, CS_WATER_RISE + 1, 4):
                col, tag, opaque, wl, wat = frame(A, n, water, (water // 4) % 3, (water // 4) % 6)
                im = save(col, os.path.join(png, "_tmp.png"), 1)
                y0 = max(0, min(wl - 24, PIC_END - 56))
                strip.append(im.crop((0, y0, 384, y0 + 56)))
            os.remove(os.path.join(png, "_tmp.png"))
            sheet = Image.new("RGB", (384 * 3, 56 * ((len(strip) + 2) // 3)))
            for i, s in enumerate(strip):
                sheet.paste(s, ((i % 3) * 384, (i // 3) * 56))
            sheet.resize((sheet.width * 2, sheet.height * 2), Image.NEAREST).save(os.path.join(png, f"{n}p_strip.png"))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
