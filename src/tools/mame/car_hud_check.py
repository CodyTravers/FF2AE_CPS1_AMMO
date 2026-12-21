"""The bonus stages' big digits (FF2 $82:D060) in a sandbox snapshot against FF2's place, pixel for pixel.

usage: python3 -I car_hud_check.py <ff2 dump base> <snapshot.png>... [--lives n] [--out <dir>]

FF2's side: the dump's BG3 HUD rows 2-3 (map word $4C00, 2bpp characters at word $4000, CGRAM's BG3
palettes; colours as CPS-1 shows them, 4 bits a component, n * 17) with each player's five digits
($24C0 + 2 n top, + $10 bottom, n from $82:E967; palette 6) at FF2's columns (player 1 at 3, player 2
at 20) set to the digits the snapshot shows, widened (screen column X shows FF2 pixel 2X / 3). The
snapshot's digits are read by trying each digit at each place. Each digit row pair is compared where
FF2's pixels are opaque (the digits' cells, columns 3-12 and 20-29) and where they are clear inside
those spans (the snapshot must show the same backdrop colour there as at the span's left edge);
lines: the vertical offset with the most equal pixels within -4..36. Prints per snapshot and player
the digits, pixels compared and equal, and the best x offset (-8..8 screen pixels: 0 is FF2's place).
--lives n: player 1's lives digit in FF2's row 3 column 2 is n (the snapshot's) and player 1's span starts at
screen column 32, the cell that mixes that digit with the first big digit.
"""
import os
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "convert"))
from snes_ppu import decode_tile  # noqa: E402

ROM = os.path.join(HERE, "..", "..", "rom", "ff2.sfc")


def main(argv):
    out = None
    if "--out" in argv:
        i = argv.index("--out")
        out = argv[i + 1]
        argv = argv[:i] + argv[i + 2:]
    lives = None
    if "--lives" in argv:
        i = argv.index("--lives")
        lives = int(argv[i + 1])
        argv = argv[:i] + argv[i + 2:]
    base, shots = argv[0], argv[1:]
    vram = open(base + ".vram", "rb").read()
    cg = np.frombuffer(open(base + ".cgram", "rb").read(), "<u2")
    rgb = np.stack([(cg & 31), (cg >> 5) & 31, (cg >> 10) & 31], 1).astype(np.int32)
    rgb = ((((rgb << 3) | (rgb >> 2)) >> 4) * 17).astype(np.int16)
    rom = open(ROM, "rb").read()
    dig = [rom[2 * 0x8000 + 0xE967 - 0x8000 + d] << 1 for d in range(10)]
    tmpl = [[vram[(0x4C00 + r * 32 + c) * 2] | (vram[(0x4C00 + r * 32 + c) * 2 + 1] << 8) for c in range(32)] for r in range(4)]
    if lives is not None:                          # player 1's lives digit (row 3, column 2) as the snapshot's
        tmpl[3][2] = 0x2830 + lives

    def render(words2):
        """rows 2-3 (16 lines) of 32 words each -> colours (16, 256, 3), opaque mask"""
        col = np.zeros((16, 256, 3), np.int16)
        op = np.zeros((16, 256), bool)
        for r in range(2):
            for c in range(32):
                w = words2[r][c]
                t = decode_tile(vram, 0x4000 * 2 + (w & 0x3FF) * 16, 2)
                if w & 0x4000:
                    t = [row[::-1] for row in t]
                if w & 0x8000:
                    t = t[::-1]
                p = (w >> 10) & 7
                for y in range(8):
                    for x in range(8):
                        if t[y][x]:
                            col[r * 8 + y, c * 8 + x] = rgb[p * 4 + t[y][x]]
                            op[r * 8 + y, c * 8 + x] = True
        X = (2 * np.arange(384)) // 3
        return col[:, X], op[:, X]

    def words_with(digits):
        w2 = [list(tmpl[2]), list(tmpl[3])]
        for pl, c0 in ((0, 3), (1, 20)):
            for i, d in enumerate(digits[pl]):
                for r in range(2):
                    t = 0x3800 | (dig[d] + 0x10 * r)
                    w2[r][c0 + 2 * i], w2[r][c0 + 2 * i + 1] = t, t + 1
        return w2

    spans = {0: (36 if lives is None else 32, 156), 1: (240, 360)}   # widened FF2 columns 3-12 and 20-29 (--lives: from 2.5)
    for shot in shots:
        snap = np.asarray(Image.open(shot).convert("RGB")).astype(np.int16)
        guess = [[0] * 5, [0] * 5]
        best_y = None
        for y0 in range(-4, 37):                   # line of FF2's BG3 row 2 in the snapshot
            if y0 < 0 or y0 + 16 > snap.shape[0]:
                continue
            ff, op = render(words_with(guess))
            sc = int(((np.abs(ff - snap[y0:y0 + 16]).max(2) == 0) & op)[:, 240:360].sum())
            if best_y is None or sc > best_y[0]:
                best_y = (sc, y0)
        y0 = best_y[1]
        sn = snap[y0:y0 + 16]
        for pl, c0 in ((0, 3), (1, 20)):            # each digit read by trying 0-9 at its place
            for i in range(5):
                sc = []
                for d in range(10):
                    g = [list(guess[0]), list(guess[1])]
                    g[pl][i] = d
                    ff, op = render(words_with(g))
                    a, b = spans[pl][0] + 24 * i, spans[pl][0] + 24 * (i + 1)
                    best = max(int(((np.abs(np.roll(ff, dx, 1) - sn).max(2) == 0) & np.roll(op, dx, 1))[:, a:b].sum())
                               for dx in range(-8, 9))
                    sc.append(best)
                guess[pl][i] = int(np.argmax(sc))
        ff, op = render(words_with(guess))
        line = [f"{os.path.basename(shot)} y {y0}"]
        for pl in (0, 1):
            a, b = spans[pl]
            res = []
            for dx in range(-8, 9):
                f, o = np.roll(ff, dx, 1)[:, a:b], np.roll(op, dx, 1)[:, a:b]
                s = sn[:, a:b]
                eq = (np.abs(f - s).max(2) == 0) & o
                res.append((int(eq.sum()), dx, int(o.sum())))
            at0 = [r for r in res if r[1] == 0][0]
            top = max(res)
            line.append(f"P{pl + 1} {''.join(map(str, guess[pl]))}: at FF2's place {at0[0]}/{at0[2]} equal, "
                        f"best x offset {top[1]:+d} ({top[0]}/{top[2]})")
        print("\t".join(line))
        if out:
            os.makedirs(out, exist_ok=True)
            pic = np.zeros((64, 384, 3), np.uint8)
            pic[:16] = np.where(op[:, :, None], ff, 0)
            pic[24:40] = sn
            d = (np.abs(ff - sn).max(2) > 0) & op
            pic[48:64] = np.stack([d * 255, d * 0, d * 0], 2)
            Image.fromarray(pic).resize((384 * 3, 64 * 3), Image.NEAREST).save(
                os.path.join(out, os.path.basename(shot)))


if __name__ == "__main__":
    main(sys.argv[1:])
