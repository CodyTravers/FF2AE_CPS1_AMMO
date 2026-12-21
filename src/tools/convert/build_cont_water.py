"""The continue screen's waterfalls, splash and water, anchored to the water line (a last chain step).

usage: python3 -I build_cont_water.py --rom <ff2.sfc> <d_continue table> <assets dir> [--foot n] [--below n]

--rom: the continue screen's frames built from the ROM (cont_art.use_rom, tools/rombuild/recorded/d_continue.tsv).

FF2 ($80:E5BB, docs/re/continue.md) moves the waterfall sprites with the water: in every frame of
the one-player continue screen the column's foot (its last line) plus BG2's vertical scroll is the same, the
32 x 40 unit repeats up from the foot and the splash's cel is drawn under it; BG2 (the water) is
added at half over them. CPS-1 has no colour math, so:
  - the water (scroll2, in front of the sprites) is opaque in each column from its top line down to
    its crest's last line (the last line of another pen than the body's) and `below` lines more,
    and every other pixel under that (the body over the wall, the splash and the figures); with
    three players its 23rd column only to the wall's end (the left half of its tiles);
  - the column ends `foot` lines under the water's top line (FF2: 5), a line no column of the crest
    under any waterfall of the three layouts starts below and none of them ends above, so the
    column's last line and the splash's first lie behind the opaque crest at every water level;
  - the column's rows from the foot up (5 rows repeat: 80 lines = 2 units), the splash's three cels
    under the foot (16 x 16 pieces that hold a pixel), a black tile (the column palette's pen 7,
    black in all six palettes) the program puts over the column's top row where it rises over the
    picture's top line.
Widened as the rest of the screen (screen x shows FF2 x 2X / 3). The tiles go into the home ranges
after the scores' (SCORES_SPR_END, SCORES_SC2_END): no later builder takes codes there. Writes
<assets dir>/contwater_assets.h and gfx.bin.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import cont_art as ca  # noqa: E402
from build_continue import q4, widen  # noqa: E402
from cps1_board import board  # noqa: E402
from cps1_gfx import cps_colour, encode_16  # noqa: E402

BOARD = board()
BODY_LINE = 40          # a water line under the crest (all body pen)
FALL_W = 48             # widened column and splash width
CREST_UNDER_FALL = {    # each layout's scroll2 x origin and waterfall x (game/sandbox/main.c cont_enter)
    1: (72, (84, 252)), 2: (72, (168,)), 3: (12, (108, 228))}
WATER_W = 240           # the widened water's period (CONT_WATER_W tiles)
END_COL = 22 % 15       # 3 players: the water's 23rd column (x 364-379) shows only its left 8 pixels, to the wall's end at 372


def header_end(out, header, macro):
    return int(re.search(macro + r" (0x[0-9a-fA-F]+)", open(os.path.join(out, header)).read()).group(1), 16)


class Codes:
    """16 x 16 tiles (pens, 15 transparent) at free codes from `first`, identical ones shared"""

    def __init__(self, gfx, layer, first, last):
        self.gfx, self.layer, self.next, self.last, self.seen = gfx, layer, first, last, {}
        self.first = first

    def code(self, pens):
        data = bytes(encode_16(pens))
        if data not in self.seen:
            if self.next > self.last:
                raise SystemExit(f"{self.layer}: no free code after 0x{self.last:04x}")
            o = BOARD.gfx_offset(self.layer, self.next)
            if any(b != 0xFF for b in self.gfx[o:o + 128]) and self.gfx[o:o + 128] != data:
                raise SystemExit(f"{self.layer} code 0x{self.next:04x} is not free")   # (a second run writes the same)
            BOARD.put(self.gfx, self.layer, self.next, data)
            self.seen[data] = self.next
            self.next += 1
        return self.seen[data]


def blocks(px, w, h):
    """{(x, y): pen 0-14} -> 16 x 16 pen blocks [(bx, by, pens)] over w x h, empty ones left out"""
    out = []
    for by in range(h // 16):
        for bx in range(w // 16):
            pens = [[15] * 16 for _ in range(16)]
            n = 0
            for y in range(16):
                for x in range(16):
                    c = px.get((bx * 16 + x, by * 16 + y))
                    if c is not None:
                        pens[y][x] = c
                        n += 1
            if n:
                out.append((bx, by, pens))
    return out


def crest_lines(wpens):
    """per FF2 water column: its top line and its crest's last line (another pen than the body's)"""
    body = wpens[BODY_LINE][0]
    top, last = [], []
    for x in range(len(wpens[0])):
        ys = [y for y in range(len(wpens)) if wpens[y][x]]
        top.append(ys[0])
        last.append(max(y for y in ys if wpens[y][x] != body))
    return top, last, body


def main():
    args = sys.argv[1:]
    foot, below = 8, 2
    for name in ("--foot", "--below"):
        if name in args:
            i = args.index(name)
            v = int(args[i + 1])
            del args[i:i + 2]
            if name == "--foot":
                foot = v
            else:
                below = v
    if len(args) != 4 or args[0] != "--rom":
        raise SystemExit(__doc__)
    sys.path.insert(0, os.path.join(HERE, "..", "rombuild"))
    import d_screens as ds
    import ff2_image as fi
    ca.use_rom(fi.load_rom(args[1]), ds.Table(args[2]))
    root, out = "-", args[3]
    gfx = BOARD.load_gfx(os.path.join(out, "gfx.bin"))
    spr = Codes(gfx, "spr", header_end(out, "scores_assets.h", "SCORES_SPR_END"), BOARD.last("spr"))
    sc2 = Codes(gfx, "sc2", header_end(out, "scores_assets.h", "SCORES_SC2_END"), BOARD.last("sc2") - 1)
    report = []

    # ---- the column from the foot up, the splash, the black tile ----
    units, splashes, fpals = ca.waterfall(root)
    unit = units[0]
    if any(cps_colour(q4(p[8])) & 0xFFF for p in fpals):
        raise SystemExit("the column palette's pen 7 is not black in every palette")
    strip = {(x, 79 - k): unit[(39 - k) % 40][x] for k in range(80) for x in range(32) if unit[(39 - k) % 40][x]}
    wstrip = {k: c - 1 for k, c in widen(strip).items()}
    rows = []                                   # rows[k]: lines foot + 1 - 16 (k + 1) .. foot - 16 k
    for k in range(5):
        y0 = 80 - 16 * (k + 1)
        row = {(x, y - y0): c for (x, y), c in wstrip.items() if y0 <= y < y0 + 16}
        bl = blocks(row, FALL_W, 16)
        if len(bl) != 3:
            raise SystemExit("a column row with an empty piece")
        rows.append([spr.code(p) for bx, by, p in bl])
    splash = []
    for sp in splashes[:3]:
        w = {k: c - 1 for k, c in widen({(x, y): sp[y][x] for y in range(32) for x in range(32) if sp[y][x]}).items()}
        splash.append([(bx * 16, by * 16, spr.code(p)) for bx, by, p in blocks(w, FALL_W, 32)])
    black = spr.code([[7] * 16 for _ in range(16)])
    report.append(f"column 5 rows x 3, splash cels {[len(s) for s in splash]} pieces, black 0x{black:04x}")

    # ---- the water ----
    wpens, wpal_of, wcols = ca.water(root)
    top, last, body = crest_lines(wpens)
    H = len(wpens)
    px = {}
    for y in range(H):
        for x in range(160):
            c = wpens[y][x]
            if c:
                solid = top[x] <= y <= last[x] + below
                if solid or (y > last[x] + below):
                    px[(x, y)] = (q4(wcols[wpal_of[y][x]][c]), solid)
    wide = widen(px)
    colours = sorted({c for c, s in wide.values()})
    if len(colours) > 15:
        raise SystemExit("the water's colours do not fit one palette")
    WW, WH = WATER_W // 16, (H + 15) // 16
    code, end = [], []
    for by in range(WH):
        for bx in range(WW):
            pens = [[15] * 16 for _ in range(16)]
            for y in range(16):
                for x in range(16):
                    X, Y = bx * 16 + x, by * 16 + y
                    v = wide.get((X, Y))
                    if v is not None and (v[1] or (X + Y) & 1):
                        pens[y][x] = colours.index(v[0])
            code.append(sc2.code(pens))
            if bx == END_COL:
                end.append([r[:8] + [15] * 8 for r in pens])
    end = [sc2.code(p) for p in end]          # after the others: their codes stay as an earlier run wrote them
    pal = [cps_colour(c) for c in colours] + [0] * (16 - len(colours))

    # ---- the foot's check: under every waterfall of every layout the crest starts at or above the
    # line under the foot and is opaque on the foot's line ----
    wtop = {X: top[(2 * X) // 3] for X in range(WATER_W)}
    wlast = {X: last[(2 * X) // 3] + below for X in range(WATER_W)}
    for n, (x0, falls) in CREST_UNDER_FALL.items():
        for fx in falls:
            xs = [(X - x0) % WATER_W for X in range(fx, fx + FALL_W)]
            t, b = max(wtop[X] for X in xs), min(wlast[X] for X in xs)
            report.append(f"{n} players, waterfall x {fx}: crest from line {t} at most, opaque to {b} at least")
            if not t <= foot + 1 or not foot + 1 <= b:
                raise SystemExit(f"foot {foot}: the crest under {n} players' waterfall at x {fx} spans {t}..{b}")

    open(os.path.join(out, "gfx.bin"), "wb").write(gfx)
    H_ = ["/* generated by tools/convert/build_cont_water.py */",
          "#ifndef CONTWATER_ASSETS_H", "#define CONTWATER_ASSETS_H",
          f"#define CONTW_SPR_FIRST 0x{spr.first:04x}", f"#define CONTW_SPR_END 0x{spr.next:04x}",
          f"#define CONTW_SC2_FIRST 0x{sc2.first:04x}", f"#define CONTW_SC2_END 0x{sc2.next:04x}",
          f"#define CONTW_FOOT {foot}               /* the column's last line, lines under the water's top line */",
          "#define CONTW_ROWS 5                /* the column's rows from the foot up repeat every 5 */",
          f"#define CONTW_BLACK 0x{black:04x}         /* pen 7 (black) everywhere */",
          "/* the column's rows from the foot up: row k at lines foot + 1 - 16 (k + 1) .. foot - 16 k, x 0 / 16 / 32 */",
          "static const unsigned short contw_fall[CONTW_ROWS][3] = {"]
    H_ += ["  {" + ", ".join(f"0x{c:04x}" for c in r) + "}," for r in rows]
    H_ += ["};", "/* the splash's cels under the foot: dx, dy, code (pieces that hold a pixel) */",
           f"static const unsigned char contw_splash_n[3] = {{{', '.join(str(len(s)) for s in splash)}}};",
           f"static const short contw_splash[3][6][3] = {{"]
    for s in splash:
        s = s + [(0, 0, 0)] * (6 - len(s))
        H_.append("  {" + ", ".join(f"{{{dx}, {dy}, 0x{c:04x}}}" for dx, dy, c in s) + "},")
    H_ += ["};", "/* the water, scroll2: rows of 15 from its top line; the crest opaque, the body every other pixel */",
           f"static const unsigned short contw_water_code[{len(code)}] = {{"]
    for i in range(0, len(code), 15):
        H_.append("  " + ", ".join(f"0x{c:04x}" for c in code[i:i + 15]) + ",")
    H_ += ["};", "/* 3 players: the water's last column (screen x 364-371, the wall's end), its tile's left half per row */",
           f"static const unsigned short contw_water_end[{len(end)}] = {{", "  " + ", ".join(f"0x{c:04x}" for c in end) + ",",
           "};", "static const unsigned short contw_water_pal[16] = {",
           "  " + ", ".join(f"0x{w:04x}" for w in pal), "};", "#endif", ""]
    open(os.path.join(out, "contwater_assets.h"), "w").write("\n".join(H_))
    report.append(f"sprite codes 0x{spr.first:04x}-0x{spr.next - 1:04x} ({spr.next - spr.first}), "
                  f"scroll2 0x{sc2.first:04x}-0x{sc2.next - 1:04x} ({sc2.next - sc2.first}), {len(colours)} water colours")
    print("\n".join(report))


if __name__ == "__main__":
    main()
