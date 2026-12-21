#!/usr/bin/env python3
"""Find the frames where stage 1's title card name ("HONG KONG 12:00PM") is drawn
in halves: one of a letter's two 8x8 scroll1 cells shows text pixels and the
other shows none (docs/re/title_card_flicker.md).

usage: title_card_flicker.py scan <frame dir> <first> <last> [pattern]
           frames: 384 x 224 PNGs as ffmpeg extracts them from a MAME -aviwrite AVI
           (pattern default f%05d.png, the number = the AVI frame = the MAME frame)
       title_card_flicker.py diff <frame dir> <first> <last> <x0,y0,x1,y1> [pattern]
           every frame whose box differs from the frame before (pixels, extent)

The name is in scroll1 rows 25-26 (TITLE_TEXT_ROW), columns 18-43 (TITLE_TEXT_COL0,
TITLE_TEXT_COLS): screen lines 184-191 (top cells) and 192-199 (bottom cells), x = 8 *
(column - 8). Text pixels are the name's three colours (white, dark blue, light blue)."""
import sys
import numpy as np
from PIL import Image

TEXT = np.array([(238, 238, 238), (0, 17, 136), (119, 119, 187)])
TOP, BOT = 184, 192
COL0, COLS = 18, 26


def text_mask(a):
    m = np.zeros(a.shape[:2], bool)
    for c in TEXT:
        m |= (a == c).all(2)
    return m


def cells(path):
    a = np.asarray(Image.open(path).convert("RGB")).astype(int)
    m = text_mask(a)
    out = []
    for c in range(COL0, COL0 + COLS):
        x = 8 * (c - 8)
        out.append((int(m[TOP:TOP + 8, x:x + 8].sum()), int(m[BOT:BOT + 8, x:x + 8].sum())))
    return out


def scan(d, a, b, pat):
    last = None
    for n in range(a, b + 1):
        cs = cells(f"{d}/{pat % n}")
        # a half letter: text in one of the column's two cells and none in the other
        top_only = [COL0 + i for i, (t, u) in enumerate(cs) if t >= 4 and u == 0]
        bot_only = [COL0 + i for i, (t, u) in enumerate(cs) if u >= 4 and t == 0]
        key = (tuple(top_only), tuple(bot_only))
        if key != last:
            print(f"{n}\ttop cells only (bottom blank): {top_only or '-'}\tbottom only: {bot_only or '-'}")
            last = key


def diff(d, a, b, box, pat):
    fr = {}
    for n in range(a, b + 1):
        fr[n] = np.asarray(Image.open(f"{d}/{pat % n}").convert("RGB").crop(box)).astype(int)
    for n in range(a + 1, b + 1):
        dp = (np.abs(fr[n] - fr[n - 1]).sum(2) > 0)
        if not dp.any():
            continue
        rows = np.nonzero(dp.any(1))[0]
        cols = np.nonzero(dp.any(0))[0]
        rev = "".join(f" REVERT{k}" for k in (2, 3, 4) if n - k >= a and (fr[n] == fr[n - k]).all())
        print(n, int(dp.sum()), f"y{rows[0] + box[1]}-{rows[-1] + box[1]} x{cols[0] + box[0]}-{cols[-1] + box[0]}{rev}")


def image(ours, ff2, out, pairs, full, ff2_full, fixed=None):
    """FF2's whole name next to ours broken (top), then each blank / repair pair of ours
    (the name's band, lines 176-207, 2x) with the frame numbers."""
    from PIL import ImageDraw
    W = 384
    f = Image.open(f"{ff2}/f{ff2_full:06d}.png").convert("RGB").resize((W, 224), Image.NEAREST)
    o = Image.open(f"{ours}/f{full:05d}.png").convert("RGB")
    band = lambda im: im.crop((60, 176, 324, 208)).resize((264 * 2, 32 * 2), Image.NEAREST)
    rows = len(pairs)
    sheet = Image.new("RGB", (W * 2 + 8, 224 + 20 + rows * (64 + 14) + 4), (24, 24, 24))
    d = ImageDraw.Draw(sheet)
    sheet.paste(f, (0, 18))
    sheet.paste(o, (W + 8, 18))
    d.text((4, 3), f"FF2 (Mesen, boot capture frame {ff2_full}): the name whole, x 1.5", fill=(255, 255, 255))
    d.text((W + 12, 3), f"ours (MAME attract demo, frame {full}): row 26 cells 26-37 blank", fill=(255, 255, 255))
    y = 224 + 20
    for a, b, what in pairs:
        d.text((4, y), f"{a}: {what[0]}", fill=(255, 200, 120))
        d.text((W + 12, y), f"{b}: {what[1]}", fill=(160, 255, 160))
        sheet.paste(band(Image.open(f"{ours}/f{a:05d}.png").convert("RGB")), (0, y + 12))
        sheet.paste(band(Image.open(f"{ours}/f{b:05d}.png").convert("RGB")), (W + 8, y + 12))
        y += 64 + 14
    if fixed:
        # HEAD's build and the patched one (MAME snapshots at the same boot frames)
        base_dir, fix_dir, snaps = fixed
        ext = Image.new("RGB", (sheet.width, sheet.height + 16 + len(snaps) * (64 + 14)), (24, 24, 24))
        ext.paste(sheet, (0, 0))
        d = ImageDraw.Draw(ext)
        d.text((4, y + 2), "HEAD (left) and with title_card_flicker.patch (right), same boot frames:", fill=(255, 255, 255))
        y += 16
        for name, boot in snaps:
            d.text((4, y), f"HEAD, boot frame {boot}", fill=(255, 200, 120))
            d.text((W + 12, y), f"patched, boot frame {boot}", fill=(160, 255, 160))
            ext.paste(band(Image.open(f"{base_dir}/{name}").convert("RGB")), (0, y + 12))
            ext.paste(band(Image.open(f"{fix_dir}/{name}").convert("RGB")), (W + 8, y + 12))
            y += 64 + 14
        sheet = ext
    sheet.save(out)


def dump(log):
    """A sandbox.lua log with DUMP_RANGES on the name's cells (rows 25-26 of columns 18-43:
    address 0x900000 + (25 + 32 * column) * 4, 8 bytes each): each boot frame where the count of
    top cells set or the columns whose top cell is set and bottom cell blank (code $4BFF) change."""
    import re
    import collections
    fr = collections.defaultdict(dict)
    for line in open(log):
        m = re.match(r"# dump boot (\d+) (\w+): (.*)", line)
        if not m:
            continue
        b = bytes(int(x, 16) for x in m.group(3).split())
        fr[int(m.group(1))][COL0 + (int(m.group(2), 16) - 0x900964) // 128] = (b[0:2].hex(), b[4:6].hex())
    last = None
    for n in sorted(fr):
        half = [c for c in sorted(fr[n]) if fr[n][c][0] != "4bff" and fr[n][c][1] == "4bff"]
        typed = sum(1 for c in fr[n] if fr[n][c][0] != "4bff")
        if (tuple(half), typed) != last:
            print(f"{n}\ttop cells set {typed}\ttop set, bottom blank: {half or '-'}")
            last = (tuple(half), typed)


def dump_ranges():
    return ",".join(f"{0x900000 + (25 + c * 32) * 4:x}:8" for c in range(COL0, COL0 + COLS))


if __name__ == "__main__":
    if sys.argv[1] == "ranges":
        print(dump_ranges())
    elif sys.argv[1] == "dump":
        dump(sys.argv[2])
    elif sys.argv[1] == "image":
        # image <our frames> <FF2 pres dir> <out.png> [<HEAD snap dir> <patched snap dir>]: the attract
        # demo's frames of out/mame_intro_loop3; the snap dirs: SNAP_BOOT="7475 7500 7591" runs
        # (snapshots 0028-0030 of an attract run to MAME frame 7800)
        fixed = None
        if len(sys.argv) > 6:
            fixed = (sys.argv[5], sys.argv[6], [("0028.png", 7475), ("0029.png", 7500), ("0030.png", 7591)])
        P = [(7534, 7538, ("blanked (blink)", "repaired (next letter)")),
             (7559, 7562, ("blanked", "repaired")),
             (7571, 7578, ("blanked", "repaired")),
             (7596, 7602, ("blanked", "repaired (last redraw)")),
             (7608, 7708, ("blanked: stays", "still blank, 100 frames on (7709: step C clears)"))]
        image(sys.argv[2], sys.argv[3], sys.argv[4], P, 7650, 1200, fixed)
    elif sys.argv[1] == "scan":
        scan(sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), sys.argv[5] if len(sys.argv) > 5 else "f%05d.png")
    else:
        diff(sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), tuple(map(int, sys.argv[5].split(","))),
             sys.argv[6] if len(sys.argv) > 6 else "f%05d.png")
