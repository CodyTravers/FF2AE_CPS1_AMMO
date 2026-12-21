"""CPS-1 graphics layout and background layer conversion shared by the stage converters
(build_stage_assets.py, build_sandbox_assets.py, measure_stages.py, build_later_areas.py): the board's
code ranges, the tilemap scans, build_layer (a layer image -> tiles, palettes and tilemap words) and c_words.

S224B (bank 0 = whole 2 MiB, 64-byte units):
  sprites  units 0x0000-0x43ff  -> 16x16 codes 0x0000-0x21ff, byte = code*128
  scroll1  units 0x4400-0x4bff  -> 8x8 codes 0x4400-0x4bff,   byte = code*64
  scroll3  units 0x4c00-0x5fff  -> 32x32 codes 0x0980-0x0bff, byte = code*512
  scroll2  units 0x6000-0x7fff  -> 16x16 codes 0x3000-0x3fff, byte = code*128
The graphics region (MAME "gfx") is 2 MiB on ffightae, 8 MiB on megaman (CPS1_BOARD, cps1_board.py), the
S224B layout in its first 2 MiB.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from cps1_gfx import (TRANSPARENT, _d2, best_palette, cps_colour_dark, encode_16,  # noqa: E402
                      encode_32, flips, optimize_palettes, reduce_colours)
from cps1_board import board  # noqa: E402

# the graphics region and each layer's codes from the board profile (cps1_board.py, CPS1_BOARD):
# ffightae and megaman share these home ranges, megaman's region is 8 MB
BOARD = board()
GFX_SIZE = BOARD.gfx_size
SPR_FIRST, SPR_LAST = BOARD.home["spr"]
SC2_FIRST, SC2_LAST = BOARD.home["sc2"]
SC3_FIRST, SC3_LAST = BOARD.home["sc3"]
BLANK_SC2 = BOARD.blank["sc2"]   # never written: all pens 15
BLANK_SC3 = BOARD.blank["sc3"]

# tilemap memory offsets (MAME cps1_v.cpp tilemap1_scan / tilemap2_scan)
def scan_sc2(col, row):
    return (row & 0x0F) + ((col & 0x3F) << 4) + ((row & 0x30) << 6)


def scan_sc3(col, row):
    return (row & 0x07) + ((col & 0x3F) << 3) + ((row & 0x38) << 6)


def blocks(img, dim):
    """Yield (bx, by, pixels) for each dim x dim block; pixels = rows of rgba."""
    W, H = img.size
    px = img.load()
    for by in range((H + dim - 1) // dim):
        for bx in range((W + dim - 1) // dim):
            rows = []
            for y in range(dim):
                row = []
                for x in range(dim):
                    X, Y = bx * dim + x, by * dim + y
                    row.append(px[X, Y] if X < W and Y < H else (0, 0, 0, 0))
                rows.append(row)
            yield bx, by, rows


GROUP_BACK, GROUP_FRONT, GROUP_SPLIT = 0, 1, 2
# CPS-B priority masks per group (pens with a set bit are drawn in front of sprites)
PRIORITY_MASKS = (0x0000, 0x7FFF, 0x7F00, 0x0000)
SPLIT_FRONT, SPLIT_BACK = 7, 8   # split palettes: pens 8-14 front, pens 0-7 back


def _pack_split(pairs):
    """Pack (front set, back set) pairs into split palettes (<= 7 front, <= 8 back)."""
    pals = []
    for f, b in sorted(pairs, key=lambda fb: -(len(fb[0]) + len(fb[1]))):
        for p in pals:
            if len(p[0] | f) <= SPLIT_FRONT and len(p[1] | b) <= SPLIT_BACK:
                p[0].update(f)
                p[1].update(b)
                break
        else:
            pals.append([set(f), set(b)])
    return [(sorted(f), sorted(b)) for f, b in pals]


def _reduce_cost(colours, n, weights=None):
    """(error, kept colours) of reducing a colour set to n of its members."""
    if len(colours) <= n:
        return 0, set(colours)
    m = reduce_colours(colours, n, weights)
    return sum(_d2(c, m[c]) * (weights.get(c, 1) if weights else 1) for c in colours), set(m.values())


def _merge_split(pals, n, weights=None):
    """Merge split palettes down to n: each time the pair whose front and back
    unions, reduced to 7 and 8 colours, lose the least."""
    pals = [(set(f), set(b)) for f, b in pals]
    cache = {}

    def cost(p, q):
        key = (frozenset(p[0]), frozenset(p[1]), frozenset(q[0]), frozenset(q[1]))
        if key not in cache:
            ef, kf = _reduce_cost(p[0] | q[0], SPLIT_FRONT, weights)
            eb, kb = _reduce_cost(p[1] | q[1], SPLIT_BACK, weights)
            cache[key] = (ef + eb, kf, kb)
        return cache[key]

    while len(pals) > n:
        best = None
        for i in range(len(pals)):
            for j in range(i + 1, len(pals)):
                c = cost(pals[i], pals[j])
                if best is None or c[0] < best[0][0]:
                    best = (c, i, j)
        (_, kf, kb), i, j = best
        pals[i] = (kf, kb)
        pals.pop(j)
    return [(sorted(f), sorted(b)) for f, b in pals]


def _best_split(fv, bv, split_pals, weights=None):
    """The split palette that maps front colours fv and back colours bv with the
    least error (the first exact one when there is one): (index, front map,
    back map)."""
    best = None
    for k, (f, b) in enumerate(split_pals):
        fm = {c: min(f, key=lambda x: _d2(c, x)) for c in fv}
        bm = {c: min(b, key=lambda x: _d2(c, x)) for c in bv}
        wt = (lambda c: weights.get(c, 1)) if weights else (lambda c: 1)
        err = sum(_d2(c, fm[c]) * wt(c) for c in fv) + sum(_d2(c, bm[c]) * wt(c) for c in bv)
        if best is None or err < best[0]:
            best = (err, k, fm, bm)
            if not err:
                break
    return best[1], best[2], best[3]


def build_layer(img, dim, limit, first, last, gfx, encode, scan, blank, report, name, prio=None, stage_cols=None,
                shared=None, variants=None, variant_pages=None, split_max=None, alt=None):
    """Convert a strip into tiles + a 64x64 tilemap (8192 words) + a palette page.

    With `prio` (the SNES priority map: 255 = in front of sprites), blocks whose
    pixels are all in front use group 1 (every pen in front); blocks that mix
    front and back pixels use group 2 and a split palette whose pens 8-14 hold
    the front colours (CPS-B priority mask $7F00); all others use group 0.
    Split palettes take at most half the page: beyond that the closest ones
    are merged and those blocks' colours remapped.

    With `stage_cols` (a dict), strips wider than the 64-column tilemap are
    kept whole: stage_cols[column][row] = (code, attribute), for streaming
    columns into the tilemap as the camera moves.

    With `shared` (a dict), the tile codes are allocated from shared["known"]
    (tile -> code) and shared["next"] (the next free code), so several layers
    converted one after another share identical tiles; both are updated.
    Palettes stay per call.

    With `variants` (images of the same size: the layer in other colour
    states, as FF2 shows it after loading other colours into its palettes),
    a pixel's colour is the tuple of its colours in img and every variant, so
    one tile and one palette pen hold it in every state; variant_pages (a
    list) receives each variant's palette page.

    With `alt` (a dict: x0, next, last), new tiles of the blocks in columns x0 and on take their codes
    from alt["next"] (updated, at most alt["last"]) instead. With alt["fit_own"] set, the palettes are fitted
    to the blocks left of x0 alone (their colours and pixel counts), and the blocks from x0 on take the
    nearest of those palettes (best_palette), so the appended blocks leave the others' fit as without them.

    The report line ends with the seams: neighbouring blocks where a colour on
    both sides of their shared edge came out as two different colours (a
    visible tile edge in a flat area)."""
    tilemap = [0] * (64 * 64 * 2)
    for i in range(64 * 64):
        tilemap[2 * i] = blank
    pp = prio.load() if prio else None
    W, H = img.size
    all_blocks = []
    vblocks = [blocks(v, dim) for v in (variants or [])]
    for bx, by, rows in blocks(img, dim):
        if vblocks:                       # colour tuples over the states, alpha last
            vrows = [next(g)[2] for g in vblocks]
            rows = [[p[:3] + sum((vr[y][x][:3] for vr in vrows), ()) + (p[3],) for x, p in enumerate(r)]
                    for y, r in enumerate(rows)]
        front, back = set(), set()
        for y, r in enumerate(rows):
            for x, p in enumerate(r):
                if not p[-1]:
                    continue
                X, Y = bx * dim + x, by * dim + y
                if pp and X < W and Y < H and pp[X, Y] == 255:
                    front.add(p[:-1])
                else:
                    back.add(p[:-1])
        all_blocks.append((bx, by, rows, front, back))

    # pixels per colour: the fitter keeps the colours of the most pixels exact
    # (flat areas spread over many tiles show any difference at the tiles' edges)
    own = (lambda bx: True) if alt is None or not alt.get("fit_own") else (lambda bx: bx < alt["x0"])
    wts = {}
    for bx, _, rows, _, _ in all_blocks:
        if not own(bx):
            continue
        for r in rows:
            for p in r:
                if p[-1]:
                    wts[p[:-1]] = wts.get(p[:-1], 0) + 1
    # palettes: split blocks get their own palettes, the rest share the remainder
    split_maps, pairs = {}, []
    for i, (bx, by, rows, front, back) in enumerate(all_blocks):
        if front and back:
            fm = reduce_colours(front, SPLIT_FRONT, wts) if len(front) > SPLIT_FRONT else {c: c for c in front}
            bm = reduce_colours(back, SPLIT_BACK, wts) if len(back) > SPLIT_BACK else {c: c for c in back}
            split_maps[i] = (fm, bm)
            pairs.append((set(fm.values()), set(bm.values())))
    split_pals = _pack_split(pairs)
    smax = limit // 2 if split_max is None else split_max
    if len(split_pals) > smax:            # at most half the page (split_max): merged, the blocks' colours remapped
        report.append(f"{name}: {len(split_pals)} split palettes merged into {smax}")
        split_pals = _merge_split(split_pals, smax, wts)
    sets = []
    for i, (bx, by, rows, front, back) in enumerate(all_blocks):
        if i in split_maps or not own(bx):
            continue
        cs = front | back
        sets.append(set(reduce_colours(cs, 15, wts).values()) if len(cs) > 15 else cs)
    normal = optimize_palettes(sets, limit - len(split_pals), weights=wts)
    def page_of(k):                       # the palette page of colour state k (0: img)
        page = []
        for p in normal:
            page += [cps_colour_dark(c[3 * k:3 * k + 3]) for c in p] + [0] * (16 - len(p))
        for f, b in split_pals:
            page += [cps_colour_dark(c[3 * k:3 * k + 3]) for c in b] + [0] * (8 - len(b))
            page += [cps_colour_dark(c[3 * k:3 * k + 3]) for c in f] + [0] * (7 - len(f)) + [0]
        return page + [0] * (512 - len(page))
    page = page_of(0)
    if variant_pages is not None:
        variant_pages += [page_of(k + 1) for k in range(len(variants or []))]
    out_rows = {}                         # (bx, by): rows of the colour each pixel came out as

    known = shared.setdefault("known", {}) if shared is not None else {}
    next_code = shared.setdefault("next", first) if shared is not None else first
    start_code = next_code
    reused = 0
    used = cols_used = changed_blocks = changed_px = 0
    groups = [0, 0, 0]
    worst = 0
    for i, (bx, by, rows, front, back) in enumerate(all_blocks):
        cols_used = max(cols_used, bx + 1)
        if not (front or back):
            continue
        used += 1
        if i in split_maps:
            fm, bm = split_maps[i]
            pi, fr, br = _best_split(set(fm.values()), set(bm.values()), split_pals, wts)
            f_list, b_list = split_pals[pi]
            group = GROUP_SPLIT
            tile, changed = [], 0
            for y, r in enumerate(rows):
                row = []
                for x, p in enumerate(r):
                    if not p[-1]:
                        row.append(TRANSPARENT)
                        continue
                    X, Y = bx * dim + x, by * dim + y
                    if pp[X, Y] == 255:
                        c = fr[fm[p[:-1]]]
                        row.append(8 + f_list.index(c))
                    else:
                        c = br[bm[p[:-1]]]
                        row.append(b_list.index(c))
                    if c != p[:-1]:
                        changed += 1
                        worst = max(worst, _d2(c, p[:-1]) ** 0.5)
                tile.append(row)
            out_rows[(bx, by)] = [[None if t == TRANSPARENT else (f_list[t - 8] if t >= 8 else b_list[t]) for t in r]
                                  for r in tile]
            pi += len(normal)
            if changed:
                changed_blocks += 1
                changed_px += changed
        else:
            colours = front | back
            pi, remap, err = best_palette(colours, normal, wts)
            group = GROUP_FRONT if front and not back else GROUP_BACK
            if err:
                changed_blocks += 1
                changed_px += sum(1 for r in rows for p in r if p[-1] and remap[p[:-1]] != p[:-1])
                worst = max(worst, max(_d2(c, remap[c]) for c in colours) ** 0.5)
            tile = [[TRANSPARENT if not p[-1] else normal[pi].index(remap[p[:-1]]) for p in r] for r in rows]
            out_rows[(bx, by)] = [[None if not p[-1] else remap[p[:-1]] for p in r] for r in rows]
        groups[group] += 1
        hit = None
        for key, fx, fy in flips(tile):
            if key in known:
                hit = (known[key], fx, fy)
                break
        new_alt = hit is None and alt is not None and bx >= alt["x0"]
        if new_alt:
            if alt["next"] > alt["last"]:
                raise ValueError(f"{name}: out of tile codes (second range)")
            code = alt["next"]
            alt["next"] += 1
            data = encode(tile)
            BOARD.put(gfx, "sc3" if len(data) == 512 else "sc2", code, data)
            known[tuple(tuple(r) for r in tile)] = code
            hit = (code, 0, 0)
        if hit is None:
            if next_code > last:
                raise ValueError(f"{name}: out of tile codes")
            code = next_code
            next_code += 1
            data = encode(tile)
            layer = "sc3" if len(data) == 512 else "sc2"
            if last > BOARD.last(layer) and not any(a <= code <= b for a, b in BOARD.ranges[layer]):
                # counting past the region's end (measuring, no graphics kept)
                gfx[code * len(data):(code + 1) * len(data)] = data
            else:
                BOARD.put(gfx, layer, code, data)
            known[tuple(tuple(r) for r in tile)] = code
            hit = (code, 0, 0)
        elif hit[0] < start_code and not new_alt:
            reused += 1
        code, fx, fy = hit
        attr = pi | (fx << 5) | (fy << 6) | (group << 7)
        if stage_cols is not None:
            stage_cols.setdefault(bx, {})[by] = (code, attr)
        if bx < 64:
            o = scan(bx, by)
            tilemap[2 * o] = code
            tilemap[2 * o + 1] = attr
    total_px = sum(1 for b in all_blocks for r in b[2] for p in r if p[-1])
    src_rows = {(b[0], b[1]): b[2] for b in all_blocks}
    seams = 0
    for (bx, by), o in out_rows.items():
        s = src_rows[(bx, by)]
        for nb, edge in (((bx + 1, by), lambda i: ((i, dim - 1), (i, 0))), ((bx, by + 1), lambda i: ((dim - 1, i), (0, i)))):
            if nb not in out_rows:
                continue
            o2, s2 = out_rows[nb], src_rows[nb]
            for i in range(dim):
                (y1, x1), (y2, x2) = edge(i)
                p, q = s[y1][x1], s2[y2][x2]
                if p[-1] and q[-1] and p[:-1] == q[:-1] and o[y1][x1] != o2[y2][x2]:
                    seams += 1
                    break
    report.append(f"{name}: {used} blocks ({groups[0]} back, {groups[1]} front, {groups[2]} split), "
                  f"{next_code - start_code} new unique tiles (codes 0x{start_code:04x}-0x{next_code - 1:04x}"
                  f"{f', {reused} blocks reuse earlier tiles' if shared is not None else ''}), "
                  f"{len(normal)} + {len(split_pals)} split palettes, {changed_blocks} blocks with changed colours, "
                  f"{changed_px}/{total_px} pixels changed ({100 * changed_px / max(total_px, 1):.1f}%), "
                  f"worst colour shift {worst:.0f}/441 RGB, {cols_used} columns, {seams} seams")
    if shared is not None:
        shared["next"] = next_code
    return tilemap, page


def c_words(name, words, per_line=16):
    lines = [f"const unsigned short {name}[{len(words)}] = {{"]
    for i in range(0, len(words), per_line):
        lines.append("  " + ", ".join(f"0x{w:04x}" for w in words[i:i + per_line]) + ",")
    lines.append("};")
    return "\n".join(lines)

