#!/usr/bin/env python3
"""The most drawn sprite frames as CPS-1 block sprites (README "Stream B", B5), a post-pass on a finished asset
folder (the last step of tools/build/build_assets.sh).

A CPS-1 sprite entry with attribute bits 8-11 / 12-15 set draws nx x ny tiles: tile (i, j) of the block is code
(c & ~0xF) + ((c + i) & 0xF) + 0x10 j at x + 16 i, y + 16 j (jtcps1 steps c + i with a carry instead: no block here
crosses a 16-code row, the build fails otherwise); with the x flip (attribute bit 5) tile i is drawn at
x + 16 (nx - 1 - i) (MAME cps1_v.cpp, cps1_render_sprites). A frame's body pieces (build_sandbox_assets.py /
build_later_areas.py: 16 x 16 cells on one grid, no two at one cell) are covered by rectangles of present cells,
the largest first; each rectangle of more than one cell gets its tiles copied to codes laid out so, in the sprite
extension range past the ending's figures (ENDFIG_SPR_END, rows of 16 codes from the next multiple of 16, every
code there still the transparent fill). Frames are taken by how often the recordings draw them (the scan
tables: weight x pieces saved per code laid out) until --budget codes are used; identical rectangles share codes.

Output, in the asset folder (refused when it holds blocks already):
- assets.h: Frame gets `blocks` (NULL: pieces only), FRAME_BLOCKS defined;
- assets.c / later_assets.c: per chosen frame an array {n, then per entry dx, dy, code, size, dxf} (size: the
  attribute's block bits; dxf = dx + 16 (nx - 1), the entry's x offset when flipped), the frame's table entry
  pointing at it; the hair pieces (stage 1's frame_hair) stay pieces, after the blocks;
- gfx.bin: the copied tiles; blocks.log: the counts.
The picture is the pieces' one: every tile at the same pixel, the same palette and flip (bo_emit, main.c).

usage: build_sprite_blocks.py <asset folder> <scan table>... [--budget N]
"""
import os
import re
import sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from cps1_board import board  # noqa: E402
import recorded  # noqa: E402

PIECE_RE = r"static const Piece %s(\d+)\[\d+\] = \{(.*?)\};"
ENTRY_RE = r"\{0x([0-9a-f]+)UL, (\d+), %s(\d+)\}"
RING = 16


def load_frames(txt, pre):
    pieces = {}
    for m in re.finditer(PIECE_RE % pre, txt, re.S):
        pieces[int(m.group(1))] = [tuple(int(v, 0) for v in t)
                                   for t in re.findall(r"\{(-?\d+), (-?\d+), (0x[0-9a-fA-F]+)\}", m.group(2))]
    keys = {int(m.group(3)): int(m.group(1), 16) for m in re.finditer(ENTRY_RE % pre, txt)}
    return pieces, keys


def cover(cells):
    """cells {(cx, cy): code}: rectangles of present cells, the largest first: [(cx, cy, w, h, codes row by row)]"""
    left = dict(cells)
    out = []
    while left:
        best = None
        for (x, y) in sorted(left):
            w = 0
            while w < 16 and (x + w, y) in left:
                w += 1
            maxw, h = w, 0
            while h < 16:
                ww = 0
                while ww < maxw and (x + ww, y + h) in left:
                    ww += 1
                if ww == 0:
                    break
                maxw, h = ww, h + 1
                if best is None or maxw * h > best[0]:
                    best = (maxw * h, x, y, maxw, h)
        _, x, y, w, h = best
        out.append((x, y, w, h, tuple(left.pop((x + i, y + j)) for j in range(h) for i in range(w))))
    return out


def body_blocks(ps, nh):
    """a frame's body pieces as blocks [(dx, dy, w, h, codes)], or None when they are not one grid"""
    body = ps[:len(ps) - nh] if nh else ps
    if not body:
        return None
    x0, y0 = min(p[0] for p in body), min(p[1] for p in body)
    cells = {}
    for dx, dy, c in body:
        if (dx - x0) % 16 or (dy - y0) % 16:
            return None
        cells[((dx - x0) // 16, (dy - y0) // 16)] = c
    if len(cells) != len(body):
        return None
    return [(x0 + 16 * cx, y0 + 16 * cy, w, h, codes) for cx, cy, w, h, codes in cover(cells)]


def main():
    args = sys.argv[1:]
    budget = 800
    if "--budget" in args:
        i = args.index("--budget")
        budget = int(args[i + 1])
        del args[i:i + 2]
    A, scans = args[0], args[1:]
    h_path, a_path, l_path = (os.path.join(A, n) for n in ("assets.h", "assets.c", "later_assets.c"))
    ah = open(h_path).read()
    if "FRAME_BLOCKS" in ah:
        raise SystemExit(f"{A}: blocks already made")
    end = re.search(r"#define ENDFIG_SPR_END (0x[0-9a-fA-F]+)", open(os.path.join(A, "endfig_assets.h")).read())
    first = (int(end.group(1), 16) + 15) & ~15
    B = board("megaman")
    last = [b for a, b in B.ranges["spr"] if a <= first <= b][0]
    rows = (last + 1 - first) // RING
    gfx = bytearray(open(os.path.join(A, "gfx.bin"), "rb").read())

    def tile(code):
        o = B.gfx_offset("spr", code)
        return gfx[o:o + 128]
    blank = bytes([0xFF]) * 128
    for c in range(first, last + 1):
        if tile(c) != blank:
            raise SystemExit(f"sprite code 0x{c:04x} is not free")

    weight = Counter()
    for p in scans:
        for (addr, entry, kind), n in recorded.load_scan(p)["frames"].items():
            weight[entry & 0xFFFFFF] += n
    at = open(a_path).read()
    lt = open(l_path).read()
    hair = [int(x) for x in re.findall(r"\d+", re.search(r"frame_hair\[\w+\] = \{(.*?)\};", at, re.S).group(1))]
    items = []                                      # (file, prefix, index, blocks, pieces, weight, hair)
    total_w = 0
    for txt, pre in ((at, "f"), (lt, "g")):
        pieces, keys = load_frames(txt, pre)
        for i, ps in pieces.items():
            nh = hair[i] if pre == "f" else 0
            bl = body_blocks(ps, nh)
            wt = weight.get(keys[i] & 0xFFFFFF, 0)
            total_w += wt * len(ps)
            if bl is None or wt == 0:
                continue
            saved = len(ps) - nh - len(bl)
            if saved > 0:
                items.append((pre, i, bl, len(ps), wt, nh, saved))
    items.sort(key=lambda t: (-(t[4] * t[6]) / max(1, sum(w * h for _, _, w, h, _ in t[2] if w * h > 1)), t[0], t[1]))

    used = 0
    have = {}                                       # (w, h, codes) -> start code
    grid = [[False] * RING for _ in range(rows)]
    chosen = []
    saved_w = 0

    def place(w, h):
        # a block's columns within one 16-code row (k + w <= 16): MAME wraps a block's code in the row's low nibble,
        # jtcps1 steps it with a carry, and the CPS-A's own behaviour is not known, so no block crosses a row
        for r in range(rows - h + 1):
            for k in range(RING - w + 1):
                if all(not grid[r + j][k + i] for j in range(h) for i in range(w)):
                    for j in range(h):
                        for i in range(w):
                            grid[r + j][k + i] = True
                    return first + RING * r + k
        return None
    for pre, i, bl, n, wt, nh, saved in items:
        new = {(w, h, codes) for _, _, w, h, codes in bl if w * h > 1 and (w, h, codes) not in have}
        cost = sum(w * h for w, h, _ in new)
        if used + cost > budget:
            continue
        starts = {}
        for w, h, codes in sorted(new, key=lambda b: (-b[1], -b[0], b[2])):
            s = place(w, h)
            if s is None:
                break
            starts[(w, h, codes)] = s
        if len(starts) != len(new):                 # no room in the rows: undo this frame's cells
            for (w, h, codes), s in starts.items():
                r, k = divmod(s - first, RING)
                for j in range(h):
                    for ii in range(w):
                        grid[r + j][k + ii] = False
            continue
        for (w, h, codes), s in starts.items():
            have[(w, h, codes)] = s
            for j in range(h):
                for ii in range(w):
                    dst = s + ii + 16 * j
                    assert (s & 15) + w <= 16, f"block at 0x{s:04x} {w} wide crosses a 16-code row"
                    o = B.gfx_offset("spr", dst)
                    gfx[o:o + 128] = tile(codes[j * w + ii])
        used += cost
        saved_w += wt * saved
        chosen.append((pre, i, bl))

    def block_array(name, bl):
        vals = [len(bl)]
        for dx, dy, w, h, codes in bl:
            code = have[(w, h, codes)] if w * h > 1 else codes[0]
            if w > 1 and (code & 15) + w > 16:
                raise SystemExit(f"block at 0x{code:04x}, {w} wide, crosses a 16-code row")
            vals += [dx, dy, code, ((w - 1) << 8) | ((h - 1) << 12), dx + 16 * (w - 1)]
        body = ", ".join(str(v) if k % 5 != 3 else f"0x{v:04x}" for k, v in enumerate(vals))
        return f"static const unsigned short {name}[{len(vals)}] = {{{body}}};\n"
    for path, txt, pre, table in ((a_path, at, "f", "const Frame frames[FRAME_COUNT] = {"),
                                  (l_path, lt, "g", "const Frame frames2[")):
        mine = [(i, bl) for p, i, bl in chosen if p == pre]
        if not mine:
            continue
        arrays = "".join(block_array(f"blk_{pre}{i}", bl) for i, bl in sorted(mine))
        k = txt.index(table)
        txt = txt[:k] + "/* block sprites (build_sprite_blocks.py) */\n" + arrays + txt[k:]
        for i, _ in mine:
            txt, n = re.subn(r"(\{0x[0-9a-f]+UL, \d+, %s%d)\}" % (pre, i), r"\1, blk_%s%d}" % (pre, i), txt)
            assert n == 1, (pre, i, n)
        open(path, "w").write(txt)
    ah = ah.replace("typedef struct { unsigned long key; unsigned short count; const Piece *pieces; } Frame;",
                    "/* blocks: NULL, or {n, then per entry dx, dy, code, size, dxf} for the body pieces (build_sprite_blocks.py) */\n"
                    "typedef struct { unsigned long key; unsigned short count; const Piece *pieces; const unsigned short *blocks; } Frame;\n"
                    "#define FRAME_BLOCKS 1")
    assert "FRAME_BLOCKS" in ah
    open(h_path, "w").write(ah)
    open(os.path.join(A, "gfx.bin"), "wb").write(gfx)
    nb = sum(len(bl) for _, _, bl in chosen)
    npc = sum(sum(w * h for _, _, w, h, _ in bl) for _, _, bl in chosen)
    print(f"blocks: {len(chosen)} frames ({sum(1 for c in chosen if c[0] == 'f')} stage 1, "
          f"{sum(1 for c in chosen if c[0] == 'g')} later), {npc} body pieces as {nb} entries; {len(have)} distinct blocks "
          f"in {used} codes from 0x{first:04x} (budget {budget}, {rows * RING} in the rows, "
          f"{rows * RING - used} left there); weighted pieces drawn saved {saved_w / total_w:.3f}")


if __name__ == "__main__":
    main()
