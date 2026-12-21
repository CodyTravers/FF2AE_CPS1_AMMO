"""Mock-ups of the arcade edition's test / service menu (milestone 6, docs/m6_test_menu.md): each
screen of Final Fight's and of Mega Man: The Power Battle's test mode reproduced cell for cell
on CPS-1's 48 x 28 grid of 8 x 8 cells, in FF2's 8 x 8 ASCII font, with this game's inputs
(three players), DIP sheet (pack_mister.py's MRA names) and sound codes (the m5 latch).

usage: python3 -I mock_test_menu.py <title capture dir> <assets dir> <ff ref dir> <mm ref dir> <out dir>

  <title capture dir>  captures/title_ff2.sh output (out/ff2_title/logo): FF2's 8 x 8 ASCII font
                       (BG3, chr $4000), as mock_scores.py reads it
  <assets dir>         out/assets_current: gfx.bin and player_pal.c (the character test's page)
  <ff ref dir>         out/m6_test/ffight_ref: MAME snapshots of Final Fight's test mode
  <mm ref dir>         out/m6_test/megaman_ref: the same for Mega Man: The Power Battle
  <out dir>            out/m6_test: ours_ff_*.png, ours_mm_*.png (384 x 224) and mockups.png

Glyph shapes are FF2's; each reference's letter colours are a ramp by glyph row (FF2's pen 1
takes row y's colour, pen 3 the edge colour), which a CPS-1 palette gives when the build's
glyph tiles carry the row as the pen. The reference images are only placed beside ours on the
sheet; nothing of theirs is drawn into ours. Output stays outside git (made from FF2's art and
the references' snapshots).
"""
import os
import re
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mock_title as mt  # noqa: E402

W, H = 384, 224

# letter colours by glyph row 0-6, and the edge (FF2's pen 3), sampled from the references
FF_TEXT = ([(255, 136, 0), (255, 153, 68), (255, 170, 85), (255, 187, 102), (255, 221, 119), (255, 255, 136),
            (255, 255, 136)], (0, 0, 136))
FF_BOOT = ([(153, 153, 34), (170, 170, 51), (187, 187, 102), (204, 204, 136), (221, 221, 170), (221, 221, 204),
            (221, 221, 204)], (0, 85, 119))
MM_TEXT = ([(255, 255, 204), (255, 255, 153), (255, 238, 102), (255, 204, 85), (255, 153, 34), (255, 119, 51),
            (255, 85, 68)], (0, 51, 102))
MM_VALUE = ([(255, 255, 255), (204, 255, 255), (153, 238, 255), (85, 204, 255), (68, 153, 255), (34, 119, 255),
             (0, 102, 238)], (119, 119, 119))
MM_PINK = ([(255, 238, 255), (255, 204, 238), (255, 170, 204), (255, 136, 187), (255, 102, 170), (255, 68, 153),
            (255, 68, 153)], (0, 51, 153))

UNDERSCORE = [[0] * 8 for _ in range(6)] + [[1] * 7 + [0], [0] + [3] * 7]   # FF2 has no '_' (its $5F is a symbol)


class Text:
    def __init__(self, font):
        self.font = font

    def put(self, img, row, col, s, style):
        rows, edge = style
        px = img.load()
        for i, ch in enumerate(s):
            if ch == " ":
                continue
            g = UNDERSCORE if ch == "_" else self.font.pens(ch)
            x0, y0 = (col + i) * 8, row * 8
            for gy, prow in enumerate(g):
                for gx, p in enumerate(prow):
                    if p == 1:
                        px[x0 + gx, y0 + gy] = rows[min(gy, 6)]
                    elif p == 3:
                        px[x0 + gx, y0 + gy] = edge


def black():
    return Image.new("RGB", (W, H), (0, 0, 0))


def spaced(s):
    return " ".join(s)


def cps_rgb(word):
    """CPS-1 palette word -> rgb (MAME cps1_v.cpp: bright = 0x0f + 2 * nibble 3; colour * 0x11 * bright / 0x2d)."""
    bright = 0x0F + ((word >> 12) << 1)
    return tuple(min(255, ((word >> s) & 15) * 0x11 * bright // 0x2D) for s in (8, 4, 0))


def colour_ramp(img, x0, y0, w, h, step, levels, chan):
    d = ImageDraw.Draw(img)
    for k, lv in enumerate(levels):
        c = tuple(lv * 17 if chan[i] else 0 for i in range(3))
        d.rectangle([x0 + k * step, y0, x0 + (k + 1) * step - 1, y0 + h - 1], fill=c)


def crosshatch(img, line, border=None):
    px = img.load()
    for y in range(H):
        for x in range(W):
            cx, cy = x % 16, y % 16
            if cx in (0, 15) or cy in (0, 15) or (cy == 8 and cx in (7, 8)):
                edge = x < 16 or x >= W - 16 or y < 16 or y >= H - 16
                px[x, y] = border if (border and edge) else line


DIGITS = {1: (2, 6, 2, 2, 7), 2: (6, 1, 2, 4, 7), 3: (6, 1, 2, 1, 6), 4: (5, 5, 7, 1, 1), 5: (7, 4, 6, 1, 6),
          6: (3, 4, 6, 5, 2), 7: (7, 1, 2, 2, 2), 8: (2, 5, 2, 5, 2)}   # our 3 x 5 switch numbers


def dip_bank(img, x0, y0, on, want=None):
    """Our drawing of a DIP bank (no reference pixels): a grey strip, 8 switches numbered 1-8,
    the slider up (Off) or down (On); a switch whose position differs from `want` on magenta."""
    d = ImageDraw.Draw(img)
    d.rectangle([x0, y0, x0 + 127, y0 + 15], fill=(221, 221, 221))
    d.line([x0, y0 + 15, x0 + 127, y0 + 15], fill=(119, 119, 119))
    for k in range(8):
        sx = x0 + k * 16
        if want is not None and ((want >> k) & 1) != ((on >> k) & 1):
            d.rectangle([sx + 1, y0 + 1, sx + 14, y0 + 14], fill=(238, 102, 187))
        d.rectangle([sx + 6, y0 + 2, sx + 13, y0 + 13], fill=(34, 34, 51))
        sy = y0 + 8 if (on >> k) & 1 else y0 + 3
        d.rectangle([sx + 7, sy, sx + 12, sy + 4], fill=(17, 255, 68) if not (on >> k) & 1 else (51, 153, 255))
        for gy, bits in enumerate(DIGITS[k + 1]):
            for gx in range(3):
                if bits >> (2 - gx) & 1:
                    d.point((sx + 1 + gx, y0 + 9 + gy), fill=(17, 17, 34))


def load_player_pal(path):
    nums = [int(x, 16) for x in re.findall(r"0x([0-9a-f]{4})", open(path).read().split("player_hair_pal")[0])]
    return [[nums[(c * 3 + v) * 16:(c * 3 + v) * 16 + 16] for v in range(3)] for c in range(3)]


def sprite_tile(gfx, code):
    """16 x 16 sprite tile `code` of the logical graphics region (cps1_gfx.py's layout) -> pens."""
    b = gfx[code * 128:code * 128 + 128]
    out = []
    for y in range(16):
        row = []
        for half in range(2):
            q = b[y * 8 + half * 4:y * 8 + half * 4 + 4]
            row += [sum(((q[p] >> (7 - x)) & 1) << p for p in range(4)) for x in range(8)]
        out.append(row)
    return out


# --------------------------------------------------------------------------------------------
# the settings shown: every switch Off (the factory settings, shell.c dsw_factory)
FACTORY = dict(coin_a="1 COIN  1 CREDIT", coin_b="1 COIN  1 CREDIT")


def ff_screens(T, gfx, ppal):
    S = {}
    o = FF_TEXT

    img = black()
    for r, t in ((4, "COLOR RAM"), (6, "WORK RAM"), (8, "SCROLL 1"), (10, "SCROLL 2"), (12, "SCROLL 3"), (14, "OBJ RAM")):
        T.put(img, r, 10, t, FF_BOOT)
        T.put(img, r, 21, "OK", FF_BOOT)
    S["boot"] = img

    # input test, three players: 3P's column 7 cells right of 2P's, as 2P's is of 1P's; COIN 3 under COIN 2
    img = black()
    T.put(img, 0, 18, "INPUT", o); T.put(img, 0, 25, "TEST", o)
    T.put(img, 2, 16, "1P", o); T.put(img, 2, 23, "2P", o); T.put(img, 2, 30, "3P", o)
    T.put(img, 3, 3, "LEVER", o); T.put(img, 11, 3, "BUTTON", o); T.put(img, 20, 3, "COIN", o)
    on = {(5, 0), (13, 1), (14, 1), (6, 2), (15, 2), (21, 0)}      # an example: 1P right, 2P start + shot1, 3P left + shot2, coin 2
    for r, c, name in ((5, 6, "RIGHT"), (6, 7, "LEFT"), (7, 7, "DOWN"), (8, 9, "UP"),
                       (13, 6, "START"), (14, 6, "SHOT1"), (15, 6, "SHOT2")):
        T.put(img, r, c, name, o)
        for p in range(3):
            T.put(img, r, 15 + 7 * p, "ON" if (r, p) in on else "OFF", o)
    for k in range(3):
        T.put(img, 20 + k, 10, str(k + 1), o)
        T.put(img, 20 + k, 15, "ON" if (20 + k, 0) in on else "OFF", o)
    T.put(img, 24, 17, "EXIT AB SHOT", o)
    S["input"] = img

    img = black()
    T.put(img, 6, 12, "TEST MODE MENU", o)
    for i, t in enumerate(("COLOR TEST", "DIP SW TEST", "IO TEST", "DOT CROSS", "CHARACTER TEST")):
        T.put(img, 10 + 2 * i, 6, t, o)
    T.put(img, 10, 5, "?", o)
    S["menu"] = img

    img = black()
    T.put(img, 0, 18, "COLOR TEST", o)
    for k, (r, c, name, chan) in enumerate(((3, 4, "RED", (1, 0, 0)), (7, 2, "GREEN", (0, 1, 0)),
                                            (11, 3, "BLUE", (0, 0, 1)), (15, 2, "WHITE", (1, 1, 1)))):
        colour_ramp(img, 64, 16 + 32 * k, 32, 32, 16, list(range(15, -1, -1)), chan)
        T.put(img, r, c, name, o)
    T.put(img, 19, 20, "BRIGHT", o)
    d = ImageDraw.Draw(img)
    d.rectangle([64, 168, 319, 183], fill=(255, 255, 255))                       # brightness nibble F
    for k in range(16):                                                         # white at brightness F .. 0
        d.rectangle([64 + 16 * k, 184, 79 + 16 * k, 199], fill=cps_rgb(((15 - k) << 12) | 0xFFF))
    T.put(img, 21, 4, "OFF", o); T.put(img, 23, 5, "ON", o)
    T.put(img, 26, 16, "EXIT AB SHOT", o)
    S["color"] = img

    # DIP SW TEST: Final Fight's lines with this sheet's values; A8 and B8 (ours) on the free rows 12 and 22
    img = black()
    T.put(img, 1, 2, "COIN", o); T.put(img, 1, 11, "CONTINUE COIN=OFF", o)
    T.put(img, 2, 4, "A SIDE= 1 COIN", o); T.put(img, 2, 20, "1 CREDIT", o)
    T.put(img, 3, 4, "B SIDE= 1 COIN", o); T.put(img, 3, 20, "1 CREDIT", o)
    T.put(img, 5, 2, "FREE PLAY =OFF", o)
    T.put(img, 7, 2, "GAME LEVEL=04 02", o)
    T.put(img, 9, 2, "BONUS", o); T.put(img, 10, 6, "1ST= 100000PTS", o)
    T.put(img, 12, 2, "TIME=NORMAL", o)
    T.put(img, 14, 2, "PLAYER= 2 PLAYERS", o)
    T.put(img, 16, 2, "SOUND=ON", o)
    T.put(img, 18, 2, "CONTINUE=ON", o)
    T.put(img, 20, 2, "FLIP=OFF", o)
    T.put(img, 22, 2, "PLAYERS HIT=ON", o)
    T.put(img, 8, 34, "87654321", o)
    for b, r in (("A", 9), ("B", 13), ("C", 17)):
        T.put(img, r, 29, "DIP " + b, o)
        T.put(img, r, 34, "OOOOOOOO", o); T.put(img, r + 1, 34, "FFFFFFFF", o); T.put(img, r + 2, 34, "FFFFFFFF", o)
    T.put(img, 24, 18, "EXIT AB SHOT", o)
    S["dip"] = img

    img = black()
    T.put(img, 1, 18, "I / O", o); T.put(img, 1, 29, "TEST", o)
    T.put(img, 4, 5, "? 1", o); T.put(img, 4, 10, "INPUT", o)
    T.put(img, 6, 7, "2", o); T.put(img, 6, 10, "OUTPUT", o)
    T.put(img, 20, 8, "ENTER A SHOT", o); T.put(img, 21, 8, "EXIT AB SHOT", o)
    S["io"] = img

    img = black()
    T.put(img, 0, 18, "OUTPUT TEST", o)
    T.put(img, 2, 6, "COIN COUNTER", o)
    T.put(img, 4, 13, "SIDE A=", o); T.put(img, 4, 22, "COIN", o); T.put(img, 4, 28, "1", o)
    T.put(img, 5, 13, "SIDE B=", o); T.put(img, 5, 22, "COIN", o); T.put(img, 5, 28, "2", o)
    T.put(img, 7, 6, "COIN LOCK", o)
    T.put(img, 9, 13, "SIDE A=OPEN", o); T.put(img, 9, 27, "A SHOT", o)
    T.put(img, 10, 13, "SIDE B=", o); T.put(img, 10, 27, "B SHOT", o)
    T.put(img, 15, 6, "SOUND CODE=02 H", o)
    T.put(img, 17, 11, "CODE SEND =1P START", o)
    T.put(img, 18, 16, "CLEAR=2P START", o)
    T.put(img, 24, 17, "EXIT AB SHOT", o)
    S["output"] = img

    img = black()
    crosshatch(img, (170, 187, 170))
    T.put(img, 24, 16, "EXIT AB SHOT", o)
    S["dot"] = img

    img = black()
    T.put(img, 1, 18, "CHARACTER", o); T.put(img, 1, 29, "TEST", o)
    T.put(img, 4, 5, "? 1", o); T.put(img, 4, 10, "OBJECT", o)
    for i, t in enumerate(("SCROLL 1", "SCROLL 2", "SCROLL 3")):
        T.put(img, 6 + 2 * i, 7, str(i + 2), o); T.put(img, 6 + 2 * i, 10, t, o)
    T.put(img, 20, 8, "ENTER A SHOT", o); T.put(img, 21, 8, "EXIT AB SHOT", o)
    S["chrmenu"] = img

    # OBJECT page: this game's sprite codes from 0 (Maki's frames), 16 a row, in Maki's colour set 0
    img = black()
    T.put(img, 0, 19, "OBJECT", o); T.put(img, 1, 3, "STAGE 00", o)
    T.put(img, 2, 4, "COLOR=00", o); T.put(img, 2, 17, "VFLIP=OFF", o); T.put(img, 2, 29, "HFLIP=OFF", o)
    pal = [cps_rgb(w) for w in ppal[0][0]]
    px = img.load()
    for row in range(8):
        T.put(img, 5 + 2 * row, 4, f"{row * 16:04X}", o)
        for k in range(16):
            t = sprite_tile(gfx, row * 16 + k)
            for y in range(16):
                for x in range(16):
                    if t[y][x] != 15:
                        px[64 + 16 * k + x, 40 + 16 * row + y] = pal[t[y][x]]
    T.put(img, 25, 16, "EXIT AB SHOT", o)
    S["object"] = img
    return S


def mm_screens(T):
    S = {}
    o, v = MM_TEXT, MM_VALUE

    img = black()
    for r, a in ((10, "WORK"), (12, "CPS0"), (14, "CPS1")):
        T.put(img, r, 17, a, o)
    for r in (10, 12, 14):
        T.put(img, r, 26, "RAM OK", o)
    S["boot"] = img

    img = black()
    T.put(img, 0, 15, spaced("TEST"), o); T.put(img, 0, 25, spaced("MENU"), o)
    for i, t in enumerate(("INPUT", "OUTPUT", "SOUND & VOICE", "COLOR", "DOT CROSS HATCH", "DIP SWITCH",
                           "MEMORY CHECK", "EXIT")):
        T.put(img, 2 + 2 * i, 16, f"{i + 1} {t}", o)
    T.put(img, 2, 14, ">", o)
    S["menu"] = img

    # input test, three players: 3P's columns 8 cells right of 2P's, as 2P's lever and digits are of 1P's
    # (the reference's 2P label sits one cell further right than its digits; kept); 3P has two shots
    img = black()
    T.put(img, 1, 12, spaced("1.INPUT"), o); T.put(img, 1, 28, spaced("TEST"), o)
    T.put(img, 4, 6, "SERVICE", o); T.put(img, 5, 6, "TEST", o)
    T.put(img, 4, 17, "0", v); T.put(img, 5, 17, "0", v)
    T.put(img, 8, 6, "COIN", o); T.put(img, 9, 6, "START", o); T.put(img, 11, 6, "LEVER", o); T.put(img, 15, 6, "SHOT", o)
    lit = {(0, "lever", 1, 2), (2, "lever", 1, 0), (1, "start", 0, 0), (2, "shot", 0, 1), (1, "shot", 0, 0)}
    for p in range(3):
        c = 16 + 8 * p
        T.put(img, 7, 16 + 9 * p if p < 2 else 33, f"{p + 1}P", o)
        for r, what in ((8, "coin"), (9, "start")):
            T.put(img, r, 17 + 8 * p, "0" if (p, what, 0, 0) not in lit else "1",
                  v if (p, what, 0, 0) not in lit else MM_PINK)
        for ly in range(3):
            for lx in range(3):
                if (ly, lx) == (1, 1):
                    continue
                T.put(img, 11 + ly, c + lx, "1" if (p, "lever", ly, lx) in lit else "0",
                      MM_PINK if (p, "lever", ly, lx) in lit else v)
        for b in range(3 if p < 2 else 2):
            T.put(img, 15, c + b, "1" if (p, "shot", 0, b) in lit else "0", MM_PINK if (p, "shot", 0, b) in lit else v)
    T.put(img, 27, 14, "EXIT = 1P & 2P START", o)
    S["input"] = img

    img = black()
    T.put(img, 1, 11, spaced("2.OUTPUT"), o); T.put(img, 1, 29, spaced("TEST"), o)
    T.put(img, 5, 10, "COIN LOCK 1P", o); T.put(img, 5, 27, "(1P SHOT1)", o)
    T.put(img, 7, 10, "COIN LOCK 2P", o); T.put(img, 7, 27, "(2P SHOT1)", o)
    T.put(img, 14, 10, "ELECTRIC COUNTER (1P SHOT2)", o)
    T.put(img, 27, 14, "EXIT = 1P & 2P START", o)
    S["output"] = img

    img = black()
    T.put(img, 1, 4, spaced("3.SOUND"), o); T.put(img, 1, 20, "&", o); T.put(img, 1, 24, spaced("VOICE"), o)
    T.put(img, 1, 36, spaced("TEST"), o)
    T.put(img, 6, 14, "SOUND CODE No.", o); T.put(img, 6, 30, "0002", v)
    for r, t in ((10, "CODE +01 = 1P UP"), (11, "CODE -01 = 1P DOWN"), (12, "CODE +10 = 1P RIGHT"),
                 (13, "CODE -10 = 1P LEFT")):
        T.put(img, r, 14, t, o)
    T.put(img, 14, 14, "REQUEST", o); T.put(img, 14, 23, "= 1P SHOT1", o)
    T.put(img, 15, 14, "STOP", o); T.put(img, 15, 23, "= 1P SHOT2", o)
    T.put(img, 27, 14, "EXIT = 1P & 2P START", o)
    S["sound"] = img

    img = black()
    T.put(img, 1, 13, spaced("4.COLOR"), o); T.put(img, 1, 29, spaced("BAR"), o)
    T.put(img, 4, 11, " ".join("0123456789ABCDEF"), o)
    for k, (r, c, name, chan) in enumerate(((6, 6, "RED", (1, 0, 0)), (11, 4, "GREEN", (0, 1, 0)),
                                            (16, 5, "BLUE", (0, 0, 1)), (21, 4, "WHITE", (1, 1, 1)))):
        colour_ramp(img, 80, 48 + 40 * k, 32, 32, 16, list(range(16)), chan)
        T.put(img, r, c, name, o)
    T.put(img, 27, 14, "EXIT = 1P & 2P START", o)
    S["color"] = img

    img = black()
    crosshatch(img, (170, 221, 238), (255, 0, 0))
    T.put(img, 1, 7, spaced("5.DOT"), o); T.put(img, 1, 19, spaced("CROSS"), o); T.put(img, 1, 31, spaced("HATCH"), o)
    T.put(img, 27, 14, "EXIT = 1P & 2P START", o)
    S["dot"] = img

    # DIP SWITCH: this sheet's 14 settings (the MRA's names), one a row; the guide's banks drawn by us
    def dip(img, guide, live, cursor, refused):
        T.put(img, 1, 14, spaced("6.DIP"), o); T.put(img, 1, 26, spaced("SWITCH"), o)
        items = (("COIN A", "1 COIN 1 CREDIT"), ("COIN B", "1 COIN 1 CREDIT"), ("2 CREDITS TO START", "OFF"),
                 ("INFINITE TIME", "OFF"), ("DIFFICULTY", "4 NORMAL"), ("DIFFICULTY 2", "2 NORMAL"),
                 ("EXTRA LIFE", "100K"), ("PLAYERS HIT EACH OTHER", "YES"), ("LIVES", "2"), ("FREE PLAY", guide[9]),
                 ("FREEZE", "OFF"), ("FLIP SCREEN", "OFF"), ("DEMO SOUNDS", "ON"), ("ALLOW CONTINUE", "YES"))
        for i, (name, val) in enumerate(items):
            T.put(img, 3 + i, 1, f"{i + 1:>2}.{name}", o)
            T.put(img, 3 + i, 27, val, MM_PINK if (i == 9 and val != "OFF") else v)
        T.put(img, 3 + cursor, 0, ">", o)
        if refused:
            T.put(img, 22, 6, "Undifined", MM_PINK); T.put(img, 24, 10, "dip_switch!!", MM_PINK)
        else:
            T.put(img, 22, 6, "Set dip_switch", v); T.put(img, 24, 10, "same the right", v)
        for k, (w, l) in enumerate(zip(guide[:3], live)):
            dip_bank(img, 248, 160 + 16 * k, l, w)
        T.put(img, 27, 14, "EXIT = 1P & 2P START", o)

    img = black()
    dip(img, [0, 0, 0] + ["OFF"] * 7, [0, 0, 0], 0, False)
    S["dip"] = img
    img = black()
    dip(img, [0, 0, 0x04] + ["OFF"] * 6 + ["ON"], [0, 0, 0], 0, True)    # guide: free play On (C3); live: Off
    S["dip_refused"] = img

    img = black()
    T.put(img, 1, 11, spaced("7.MEMORY"), o); T.put(img, 1, 29, spaced("CHECK"), o)
    for r, c, t in ((10, 16, "WORK RAM"), (12, 16, "CPS"), (12, 21, "RAM"), (14, 16, "CPS1 RAM"), (16, 16, "CPS2 RAM"),
                    (18, 16, "PROGRAM ROM0"), (19, 24, "ROM1"), (20, 24, "ROM2")):
        T.put(img, r, c, t, o)
    for r in (10, 12, 14, 16, 18, 19, 20):
        T.put(img, r, 30, "OK", o)
    S["memory"] = img
    return S


def main():
    cap, assets, ffref, mmref, out = sys.argv[1:6]
    os.makedirs(out, exist_ok=True)
    (_, _, _), vram, cgram = mt.layers(cap, mt.STEADY)
    T = Text(mt.Font(vram, 0x4000, cgram, 2, False))
    gfx = open(os.path.join(assets, "gfx.bin"), "rb").read()
    ppal = load_player_pal(os.path.join(assets, "player_pal.c"))
    ff, mm = ff_screens(T, gfx, ppal), mm_screens(T)
    for k, im in ff.items():
        im.save(os.path.join(out, f"ours_ff_{k}.png"))
    for k, im in mm.items():
        im.save(os.path.join(out, f"ours_mm_{k}.png"))

    def ref(d, name):
        if name is None:
            return None
        return Image.open(os.path.join(d, name)).convert("RGB")

    rows = [  # (label, ff ref, ours ff, mm ref, ours mm)
        ("Power-on RAM check (test mode set)", "01_boot_ram_check.png", "boot", "00_boot_ram_check.png", "boot"),
        ("Menu", "04_test_mode_menu.png", "menu", "01_test_menu.png", "menu"),
        ("Input test (ours: player 3 added)", "03_input_test_pressed.png", "input", "03_input_p1_up.png", "input"),
        ("Output test (FF: holds the sound test)", "08_output_test.png", "output", "05_output.png", "output"),
        ("FF: I/O menu  |  MM: sound & voice test", "07_io_test_menu.png", "io", "06_sound_voice.png", "sound"),
        ("Colour", "05_color_test.png", "color", "08_color_bar.png", "color"),
        ("Crosshatch", "10_dot_cross.png", "dot", "09_dot_cross_hatch.png", "dot"),
        ("DIP switches (ours: this game's sheet)", "06_dip_sw_test.png", "dip", "10_dip_switch.png", "dip"),
        ("FF: character test menu  |  MM: DIP exit refused", "11_character_test_menu.png", "chrmenu",
         "12_dip_switch_exit_refused.png", "dip_refused"),
        ("FF: OBJECT viewer (ours: our sprites)  |  MM: memory check", "12_character_object.png", "object",
         "14_memory_check_done.png", "memory"),
    ]
    cw, ch, lab, gap = mt.W43, mt.H43, 26, 10
    head = 40
    sheet = Image.new("RGB", (4 * cw + 5 * gap, head + len(rows) * (ch + lab + gap)), (24, 24, 24))
    d = ImageDraw.Draw(sheet)
    for i, t in enumerate(("Final Fight (MAME, reference)", "Ours, Final Fight's layout",
                           "Mega Man: The Power Battle (MAME, reference)", "Ours, Mega Man's layout")):
        d.text((gap + i * (cw + gap) + 4, 12), t, fill=(255, 255, 160))
    for j, (label, fr, fo, mr, mo) in enumerate(rows):
        y = head + j * (ch + lab + gap)
        d.text((gap + 4, y + 6), label, fill=(255, 255, 255))
        for i, im in enumerate((ref(ffref, fr), ff[fo], ref(mmref, mr), mm[mo])):
            sheet.paste(mt.at43(im), (gap + i * (cw + gap), y + lab))
    sheet.save(os.path.join(out, "mockups.png"))
    print(f"wrote {len(ff)} + {len(mm)} screens and mockups.png ({sheet.size[0]} x {sheet.size[1]})")


if __name__ == "__main__":
    main()
