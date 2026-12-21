"""Stage backgrounds for the CPS-1 sandbox: every area of FF2's stage 1, from
whole-area renders of FF2's decompressed stage map (render_area_map.py).
A library: build_sandbox_assets.py calls build_stage(); measure_stages.py and
build_later_areas.py use its helpers.

<maps dir> holds area0/, area1/, ... each with bg0_map.png / bg0_prio.png (the
street layer, BG1), bg1_map.png / bg1_prio.png (the back layer, BG2) and
layout.txt, in FF2 world pixels from the page grid's origin (x 0; y = the
layer's first page row x 256). Each area's work RAM is one moment inside that
area (built from the ROM, tools/rombuild/grp_a_stage.py): it gives the
collision cells ($7E:E000, sized by the largest block number in the block
table $D62D) and the camera layout (cam $AB3D/$AB41, second layer
$AB45/$AB49, second layer mode $AB5E).

Arcade aspect: both layers are widened 3/2 (screen column X shows FF2 column
2X/3). The street goes to scroll2 (16x16 tiles), the back layer to scroll3
(32x32). FF2's high-priority street pixels are drawn in front of sprites
(build_m0_assets.build_layer: tile groups 1 and 2). A back layer that scrolls
with the street (mode $AB5E = 2: full speed) has its high-priority pixels
merged into the street layer as front pixels: on the SNES they cover the
street's low-priority pixels, which CPS-1's scroll3 (always behind scroll2)
cannot. Slower back layers keep them in scroll3.

Background block copies ($80:A340: broken walls and obstacles, the scenery
animators): FF2 copies a block of its stage map (source in map pixels) onto
the screen tilemap, and with "keep" into the map too. Its 8-pixel tiles
widened 3/2 do not fall on CPS-1's 16-pixel tiles, so each copy the game
makes (a log of `bgcopy` lines, tools/bot/bot_host.c with BGCOPY=1) is
applied to the area's map in its work RAM, the street layer rendered
again, and the CPS-1 cells the copied block touches cut out of it; they are
converted with the area's street (appended to its right, so they share its
palettes and tiles) and kept as a patch keyed by the copy's parameters
(stage_patches). Street layer (BG1) copies only.

The line wobble (type $21, stage 1's third area): FF2's HDMA sets BG1's
vertical scroll for screen lines 0-135 to $DC6F instead of $2034 (table
$84:F25B), moving the street's top 0-3 lines down while the rest stays.
CPS-1 has no per-line vertical scroll, so the street is converted three more
times with its lines above the split (136 + the street's first screen line)
moved down 1, 2 and 3 lines, for the columns the camera shows while the
object lives (progress below $1A0): stage_wobble.

Street palettes by screen window (pstates): 32 palettes for a whole area
leave a third of area 0's street pixels a shade off, and FF2 itself loads
other colours as area 0's camera moves on: its level script's op $85
($80:8E32) copies palette set n (192 bytes from $7F:8000 + 192n, BG
palettes 2-7) into the palette buffer, sets 0, 1 and 2 at scroll progress 0,
$110 and $2F0 (camera 256, 528 and 1008); stage 1 has no other loads (area 1
set 3, area 2 sets 4 and 6, the latter at progress $1A0, camera 672). Such
an area's street is converted in windows of 24 columns (384
pixels, one screen; FF2 x 256w..256w + 255), each with 16 palettes fitted to
it alone and rendered with the colours FF2 holds while the camera shows it
(the last state whose camera is at most 256w + 1); even windows use
palettes 0-15, odd ones 16-31, so the two windows a screen can show have
theirs at once (area<n>_winpal: 16 palettes per window, loaded as the
camera moves). Block copies and the wobble's cells are converted with the
window they lie in.

Colours: every render is taken to CPS-1's 4 bits a component first (quant),
and build_layer fits palettes by pixel counts (the flat colours stay exact
across tiles) and counts the seams left. Colour states: FF2's palette loads
(the pstates' camera x) also change colours of the back layer, and the
palette cycle (type $26, pcycle) changes both layers' colours: such a layer
is converted once with each pixel's colour as the tuple of its colours in
every state, and the area's state_pens list the pens that differ with each
state's colours, for the sandbox to load. An area with both (area 2: sets 4
and 6, the cycle on palettes 2 and 6) has a state per (set, cycle state),
set-major (cycle_x: each set's camera x; StageArea.cycle: cycle states per
set).

Tile codes are shared by every area (the graphics ROM holds them all: scroll2
codes 0x3000-0x3FFE, scroll3 0x0980-0x0BFE; the last code of each is the
blank). Palettes are per area: 32 for each layer. Every layer is kept whole as
columns (per column: rows x (code, attribute)) for streaming into the 64x64
tilemaps; the tallest layer (512 px) fits the tilemaps' height (scroll2 1,024
px, scroll3 2,048 px), so no row streaming is needed.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import build_m0_assets as m0  # noqa: E402
import render_area_map as ram  # noqa: E402
from PIL import Image, ImageChops  # noqa: E402
from snes_ppu import palette  # noqa: E402

SC2_DIM, SC3_DIM = 16, 32


def widen(img):
    """FF2 pixels -> arcade-aspect pixels: 3/2 as wide, nearest column
    (screen column X shows FF2 column 2X/3)."""
    out = Image.new(img.mode, (img.width * 3 // 2, img.height))
    for X in range(out.width):
        out.paste(img.crop((2 * X // 3, 0, 2 * X // 3 + 1, img.height)), (X, 0))
    return out


QUANT = [(i >> 4) * 17 for i in range(256)] * 3 + list(range(256))


def quant(img):
    """Colours as CPS-1 shows them (4 bits a component, n -> n * 17): FF2
    colours that differ only below that are one colour to the palette fitter.
    A colour with every component under 16 that is not black (an FF2 channel
    of 1, e.g. area 9's night sky, BG2 colour $0400) is kept as it is: 4 bits
    would make it black, cps1_gfx.cps_colour_dark gives it a level."""
    q = img.point(QUANT)
    hi = ImageChops.lighter(ImageChops.lighter(img.getchannel(0), img.getchannel(1)), img.getchannel(2))
    dark = hi.point([255 if 0 < v < 16 else 0 for v in range(256)])
    if not dark.getbbox():
        return q
    return Image.composite(img, q, dark)


def w16(w, a):
    return w[a] | (w[a + 1] << 8)


def layout_rows(path):
    rows = {}
    for line in open(path):
        m = re.match(r"bg(\d): rows \[([\d, ]+)\]", line)
        if m:
            rows[int(m.group(1))] = [int(r) for r in m.group(2).split(",")]
    return rows


def merge_front(bg0, p0, bg1, p1, dx, dy):
    """Copy the back layer's high-priority pixels into the street layer as
    front pixels (street pixel (x, y) lies over back pixel (x + dx, y + dy))
    unless a high-priority street pixel covers them; remove them all from the
    back layer. Returns (moved, outside the street image)."""
    a, pa, b, pb = bg0.load(), p0.load(), bg1.load(), p1.load()
    moved = outside = 0
    for y in range(bg1.height):
        for x in range(bg1.width):
            if pb[x, y] != 255:
                continue
            X, Y = x - dx, y - dy
            if 0 <= X < bg0.width and 0 <= Y < bg0.height:
                if pa[X, Y] != 255:
                    a[X, Y] = b[x, y]
                    pa[X, Y] = 255
                    moved += 1
            else:
                outside += 1
            b[x, y] = (0, 0, 0, 0)
            pb[x, y] = 0
    return moved, outside


def cells_of(w):
    """The area's collision cells: blocks 0..max of the block table, 0x200
    bytes each, plus the word past the end that a read of the last cell
    touches."""
    table = w[0xD62D:0xD62D + 256]
    blocks = [table[i] for i in range(0, 256, 2) if table[i] != 0xFF]
    n = (max(blocks) + 1) * 0x200 if blocks else 0
    return w[0xE000:0xE000 + n + 2]


def read_copies(path):
    """bgcopy lines -> {area: [(src_x, src_y, dst_x, dst_y, width, rows, layer), ...]} (each once)"""
    out = {}
    for line in open(path):
        f = line.split()
        if not f or f[0] != "bgcopy":
            continue
        a, sx, sy, dx, dy, w, r, _keep, layer = (int(v) for v in f[1:10])
        k = (sx, sy, dx, dy, w, r, layer)
        if k not in out.setdefault(a, []):
            out[a].append(k)
    return out


def apply_copy(w, copy):
    """$80:A340 on the stage map in bank $7F (pages $AB67): width x rows 8x8 entries"""
    sx, sy, dx, dy, width, rows, _layer = copy
    pages = [w[0xAB67 + 2 * i] | (w[0xAB68 + 2 * i] << 8) for i in range(256)]

    def at(x, y):
        p = pages[((y >> 8) & 7) * 32 + ((x >> 8) & 31)]
        return None if p == 0xFFFF else 0x10000 + p + (((y & 255) >> 3) * 32 + ((x & 255) >> 3)) * 2
    for ty in range(rows):
        for tx in range(width):
            s, d = at(sx + tx * 8, sy + ty * 8), at(dx + tx * 8, dy + ty * 8)
            if s is not None and d is not None:
                w[d:d + 2] = w[s:s + 2]


def columns(cols, ncols, nrows, blank):
    words = []
    for bx in range(ncols):
        col = cols.get(bx, {})
        for by in range(nrows):
            code, attr = col.get(by, (blank, 0))
            words += [code, attr]
    return words


WIN_COLS = 24                                      # a screen of scroll2 columns
WOBBLE_SPLIT = 136                                 # screen lines 0-135 ($84:F25B: $40 + $48 lines)


def build_stage(gfx, maps, dumps, report, copies=None, video=None, wobble=None, pstates=None, pcycle=None,
                cycle_x=None, read=None):
    """Convert every area into `gfx`; returns (header lines, C source text).
    dumps: per area its work RAM key; copies: read_copies() of a bgcopy log; video: per area (vram, cgram)
    keys (needed with copies); wobble: {area: the
    street image line on screen line 0 while the wobble runs}; pstates: {area:
    [(camera x from, palette as palette()), ...]} for a street converted by
    windows (needs video for the area); pcycle: {area: [palette as palette(),
    ...]}: the colour states of the palette-cycling object (type $26), both
    layers converted once with a palette page per state (needs video);
    cycle_x: {area: [camera x, ...]}: with a palette cycle, FF2's palette set
    loads (level script op $85) as camera states, pcycle then holding each
    set's cycle states in turn (set-major). read: a work RAM or video key -> its
    bytes (build_sandbox_assets.rom_moments: recorded moments built from the ROM)."""
    pstates = pstates or {}
    pcycle = pcycle or {}
    cycle_x = cycle_x or {}
    wobble = wobble or {}
    wobbles = []
    copies = copies or {}
    patches = []
    sc2 = {"next": m0.SC2_FIRST}
    sc3 = {"next": m0.SC3_FIRST}
    h, c, entries = [], [], []
    for a, dump in enumerate(dumps):
        d = os.path.join(maps, f"area{a}")
        w = read(dump)
        rows = layout_rows(os.path.join(d, "layout.txt"))
        bg0 = quant(Image.open(os.path.join(d, "bg0_map.png")).convert("RGBA"))
        p0 = Image.open(os.path.join(d, "bg0_prio.png")).convert("L")
        bg1 = quant(Image.open(os.path.join(d, "bg1_map.png")).convert("RGBA"))
        p1 = Image.open(os.path.join(d, "bg1_prio.png")).convert("L")
        y0, y1 = rows[0][0] * 256, rows[1][0] * 256
        cam = (w16(w, 0xAB3D), w16(w, 0xAB41))
        cam2 = (w16(w, 0xAB45), w16(w, 0xAB49))
        mode = w[0xAB5E]
        hi1 = sum(1 for v in p1.getdata() if v == 255)
        if mode == 2:
            dx, dy = cam2[0] - cam[0], (cam2[1] - y1) - (cam[1] - y0)
            moved, outside = merge_front(bg0, p0, bg1, p1, dx, dy)
            report.append(f"area {a}: back layer at full speed (mode 2, offset {cam2[0] - cam[0]}, "
                          f"{cam2[1] - cam[1]}): {moved} of its {hi1} high-priority pixels merged into the "
                          f"street as front pixels ({outside} outside the street image)")
        else:
            report.append(f"area {a}: back layer mode {mode}: its {hi1} high-priority pixels stay in scroll3")
        street, prio, back = widen(bg0), widen(p0), widen(bg1)
        n2, r2 = -(-street.width // SC2_DIM), -(-street.height // SC2_DIM)
        states = sorted(pstates.get(a, []), key=lambda t: t[0])

        def state_of(col):                          # the colour state of the window holding a column
            x = (col // WIN_COLS) * 256 + 1
            return max([i for i, (c0_, _) in enumerate(states) if c0_ <= x] or [0])
        if states:
            vram_s = read(video[a][0])
            pages_s = [w[0xAB67 + 2 * i] | (w[0xAB68 + 2 * i] << 8) for i in range(256)]
            renders, backs = [], []
            for _, pal_s in states:
                img, pri, _ = ram.render(w, vram_s, pal_s, pages_s, rows[0], 0)
                img = quant(img)
                backs.append(widen(quant(ram.render(w, vram_s, pal_s, pages_s, rows[1], 0)[0])))
                if mode == 2:
                    merge_front(img, pri, bg1.copy(), p1.copy(), dx, dy)
                renders.append((widen(img), widen(pri)))
        cycle_streets, cycle_backs = [], []
        if a in pcycle:                            # the palette cycle's states: both layers rendered in each
            if states or copies.get(a) or mode == 2:
                raise ValueError(f"area {a}: a palette cycle with windows, block copies or a merged back layer")
            vram_c = read(video[a][0])
            pages_c = [w[0xAB67 + 2 * i] | (w[0xAB68 + 2 * i] << 8) for i in range(256)]
            for pal_c in pcycle[a]:
                cycle_streets.append(widen(quant(ram.render(w, vram_c, pal_c, pages_c, rows[0], 0)[0])))
                cycle_backs.append(widen(quant(ram.render(w, vram_c, pal_c, pages_c, rows[1], 0)[0])))
            street, back = cycle_streets[0], cycle_backs[0]
        cut = []                                   # (copy, first column, first row, columns, rows, appended at)
        if copies.get(a):
            vram = read(video[a][0])
            pal = palette(read(video[a][1]))
            extra = []
            for cp in copies[a]:
                if cp[6] != 0:
                    report.append(f"area {a}: copy {cp} on the back layer: not drawn")
                    continue
                w2 = bytearray(w)
                apply_copy(w2, cp)
                pages = [w2[0xAB67 + 2 * i] | (w2[0xAB68 + 2 * i] << 8) for i in range(256)]
                c0 = (cp[2] * 3 // 2) // SC2_DIM
                img, pri, _ = ram.render(w2, vram, states[state_of(c0)][1] if states else pal, pages, rows[0], 0)
                img = quant(img)
                if mode == 2:
                    b1, q1 = bg1.copy(), p1.copy()
                    merge_front(img, pri, b1, q1, dx, dy)
                c0 = (cp[2] * 3 // 2) // SC2_DIM
                c1 = min(n2, ((cp[2] + cp[4] * 8) * 3 // 2 + SC2_DIM - 1) // SC2_DIM)
                rr0 = max(0, (cp[3] - y0) // SC2_DIM)
                rr1 = min(r2, (cp[3] - y0 + cp[5] * 8 + SC2_DIM - 1) // SC2_DIM)
                if c1 <= c0 or rr1 <= rr0:
                    report.append(f"area {a}: copy {cp} outside the street image")
                    continue
                box = (c0 * SC2_DIM, rr0 * SC2_DIM, c1 * SC2_DIM, rr1 * SC2_DIM)
                extra.append((cp, c0, rr0, c1 - c0, rr1 - rr0, widen(img).crop(box), widen(pri).crop(box), []))
        else:
            extra = []
        if a in wobble:                            # the street's top lines moved down 1-3 lines
            split = WOBBLE_SPLIT + wobble[a]
            c0 = max(0, (256 * 3 // 2) // SC2_DIM - 1)
            c1 = min(n2, ((256 + 0x1A0 + 256) * 3 // 2) // SC2_DIM + 2)
            nr = min(r2, (split + SC2_DIM - 1) // SC2_DIM)
            box = (c0 * SC2_DIM, 0, c1 * SC2_DIM, nr * SC2_DIM)
            def moved(img, k, mode_):              # the image's lines above the split moved down k
                v = img.copy()
                v.paste(Image.new(mode_, (img.width, split), 0), (0, 0))
                v.paste(img.crop((0, 0, img.width, split - k)), (0, k))
                return v.crop(box)
            for k in (1, 2, 3):
                extra.append((("wobble", k), c0, 0, c1 - c0, nr, moved(street, k, "RGBA"), moved(prio, k, "L"),
                              [moved(st, k, "RGBA") for st in cycle_streets[1:]]))
        if states:                                 # by windows (see the module doc)
            cols2, win_pals, ecells = {}, [], [dict() for _ in extra]
            for wi in range(-(-n2 // WIN_COLS)):
                w0, w1 = wi * WIN_COLS, min(n2, (wi + 1) * WIN_COLS)
                st_img, st_pri = renders[state_of(w0)]
                parts = []                          # (extra index, column in it, appended column)
                for k, (cp, c0, rr0, nc, nr, im, pr, _) in enumerate(extra):
                    for i in range(nc):
                        if w0 <= c0 + i < w1:
                            parts.append((k, i))
                win = Image.new("RGBA", ((w1 - w0 + len(parts)) * SC2_DIM, st_img.height), (0, 0, 0, 0))
                wpr = Image.new("L", win.size, 0)
                win.paste(st_img.crop((w0 * SC2_DIM, 0, w1 * SC2_DIM, st_img.height)), (0, 0))
                wpr.paste(st_pri.crop((w0 * SC2_DIM, 0, w1 * SC2_DIM, st_img.height)), (0, 0))
                for j, (k, i) in enumerate(parts):
                    cp, c0, rr0, nc, nr, im, pr, _ = extra[k]
                    x = (w1 - w0 + j) * SC2_DIM
                    win.paste(im.crop((i * SC2_DIM, 0, (i + 1) * SC2_DIM, im.height)), (x, rr0 * SC2_DIM))
                    wpr.paste(pr.crop((i * SC2_DIM, 0, (i + 1) * SC2_DIM, pr.height)), (x, rr0 * SC2_DIM))
                wc = {}
                _, pg = m0.build_layer(win, SC2_DIM, 16, m0.SC2_FIRST, m0.SC2_LAST - 1, gfx, m0.encode_16,
                                       m0.scan_sc2, m0.BLANK_SC2, report, f"area {a} scroll2 street window {wi}",
                                       prio=wpr, stage_cols=wc, shared=sc2)
                win_pals.append(pg[:256])
                half = 16 * (wi & 1)
                for col, rws in wc.items():
                    dst = cols2.setdefault(w0 + col, {}) if col < w1 - w0 else ecells[parts[col - (w1 - w0)][0]]
                    for row, (code, attr) in rws.items():
                        v = (code, attr + half)
                        if col < w1 - w0:
                            dst[row] = v
                        else:
                            dst[(parts[col - (w1 - w0)][1], row)] = v
            page2 = win_pals[0] + (win_pals[1] if len(win_pals) > 1 else [0] * 256)
            for k, (cp, c0, rr0, nc, nr, im, pr, _) in enumerate(extra):
                words = []
                for i in range(nc):
                    for j in range(nr):
                        words += list(ecells[k].get((i, rr0 + j), (m0.BLANK_SC2, 0)))
                if cp[0] == "wobble":
                    wobbles.append((a, wobble[a], cp[1], c0, nc, nr, words))
                else:
                    patches.append((a, cp, c0, rr0, nc, nr, words))
            extra = []
        else:
            win_pals = []
        street_states = cycle_streets[1:]
        if extra:
            x = n2 * SC2_DIM
            wide = Image.new("RGBA", (x + sum(e[3] for e in extra) * SC2_DIM, street.height), (0, 0, 0, 0))
            wpri = Image.new("L", wide.size, 0)
            wides = [wide.copy() for _ in street_states]
            wide.paste(street, (0, 0)); wpri.paste(prio, (0, 0))
            for wv, st in zip(wides, street_states):
                wv.paste(st, (0, 0))
            for cp, c0, rr0, nc, nr, im, pr, ims in extra:
                wide.paste(im, (x, rr0 * SC2_DIM)); wpri.paste(pr, (x, rr0 * SC2_DIM))
                for wv, imv in zip(wides, ims):
                    wv.paste(imv, (x, rr0 * SC2_DIM))
                cut.append((cp, c0, rr0, nc, nr, x // SC2_DIM))
                x += nc * SC2_DIM
            street, prio, street_states = wide, wpri, wides
        cols3 = {}
        pages2 = []
        if not states:
            cols2 = {}
            _, page2 = m0.build_layer(street, SC2_DIM, 32, m0.SC2_FIRST, m0.SC2_LAST - 1, gfx, m0.encode_16,
                                      m0.scan_sc2, m0.BLANK_SC2, report, f"area {a} scroll2 street", prio=prio,
                                      stage_cols=cols2, shared=sc2, variants=street_states or None,
                                      variant_pages=pages2)
        # the back layer in each colour state (FF2's palette loads change its colours too): one tile set,
        # a palette page per state (a pen holds a colour tuple over the states)
        pages3 = []
        variants = (backs[1:] if states and mode != 2 else None) or cycle_backs[1:] or None
        _, page3 = m0.build_layer(back, SC3_DIM, 32, m0.SC3_FIRST, m0.SC3_LAST - 1, gfx, m0.encode_32,
                                  m0.scan_sc3, m0.BLANK_SC3, report, f"area {a} scroll3 back", stage_cols=cols3,
                                  shared=sc3, variants=variants, variant_pages=pages3)
        n3, r3 = -(-back.width // SC3_DIM), -(-back.height // SC3_DIM)
        for cp, c0, rr0, nc, nr, at in cut:            # the patches' cells, column by column
            words = []
            for i in range(nc):
                for j in range(nr):
                    words += list(cols2.get(at + i, {}).get(rr0 + j, (m0.BLANK_SC2, 0)))
            if cp[0] == "wobble":
                wobbles.append((a, wobble[a], cp[1], c0, nc, nr, words))
            else:
                patches.append((a, cp, c0, rr0, nc, nr, words))
        if cut:
            report.append(f"area {a}: {len(cut)} block copy patches and wobble sets, {sum(e[3] * e[4] for e in cut)} cells")
        cells = cells_of(w)
        report.append(f"area {a}: scroll2 {n2} x {r2}, scroll3 {n3} x {r3} tiles; collision cells "
                      f"{len(cells) - 2} bytes")
        c.append(m0.c_words(f"area{a}_sc2", columns(cols2, n2, r2, m0.BLANK_SC2)))
        c.append(m0.c_words(f"area{a}_sc3", columns(cols3, n3, r3, m0.BLANK_SC3)))
        c.append(m0.c_words(f"area{a}_pal_sc2", page2))
        c.append(m0.c_words(f"area{a}_pal_sc3", page3))
        if win_pals:
            c.append(m0.c_words(f"area{a}_winpal", [v for pg in win_pals for v in pg]))
        nstates = len(pages3) + 1 if pages3 else 0
        if nstates:                              # the pens that differ between the states, each state's colours
            pens = [(2, i) for i in range(512) if pages2 and any(pg[i] != page2[i] for pg in pages2)]
            pens += [(3, i) for i in range(512) if any(pg[i] != page3[i] for pg in pages3)]
            words = [len(pens)] + [(pg << 9) | i for pg, i in pens]
            for k in range(nstates):
                words += [([page2] + pages2)[k][i] if pg == 2 else ([page3] + pages3)[k][i] for pg, i in pens]
            c.append(m0.c_words(f"area{a}_state_pens", words))
            report.append(f"area {a}: {nstates} colour states, {len(pens)} pens differ between them")
        ncyc = len(pcycle[a]) // len(cycle_x.get(a, [0])) if a in pcycle else 0
        xs = [x for x, _ in states] if states else [x for x in cycle_x.get(a, []) for _ in range(ncyc)]
        if nstates and xs:
            c.append(m0.c_words(f"area{a}_state_x", xs))
        c.append(f"const unsigned char area{a}_cells[{len(cells)}] = {{")
        c += ["  " + ",".join(str(b) for b in cells[i:i + 24]) + "," for i in range(0, len(cells), 24)]
        c.append("};")
        entries.append(f"  {{area{a}_sc2, area{a}_sc3, {n2}, {r2}, {n3}, {r3}, {y0}, {y1}, "
                       f"area{a}_pal_sc2, area{a}_pal_sc3, area{a}_cells, {len(cells)}, "
                       f"{f'area{a}_winpal' if win_pals else '0'}, {len(win_pals)}, "
                       f"{f'area{a}_state_pens' if nstates else '0'}, "
                       f"{f'area{a}_state_x' if nstates and xs else '0'}, {nstates}, {ncyc}}},")
    for i, (a, cp, c0, rr0, nc, nr, words) in enumerate(patches):
        c.append(m0.c_words(f"patch{i}", words))
    for a, line0, k, c0, nc, nr, words in wobbles:
        c.append(m0.c_words(f"wobble{a}_{k}", words))
    areas_w = sorted({wb[0] for wb in wobbles})
    c.append(f"const StageWobble stage_wobble[{max(1, len(areas_w))}] = {{")
    for a in areas_w:
        ws = sorted(wb for wb in wobbles if wb[0] == a)
        c.append(f"  {{{a}, {ws[0][1]}, {ws[0][3]}, {ws[0][4]}, {ws[0][5]}, "
                 f"{{wobble{a}_1, wobble{a}_2, wobble{a}_3}}}},")
    if not areas_w:
        c.append("  {0xFF}")
    c.append("};")
    c.append(f"const BgPatch stage_patches[{max(1, len(patches))}] = {{")
    c += [f"  {{{a}, {cp[0]}, {cp[1]}, {cp[2]}, {cp[3]}, {cp[4]}, {cp[5]}, {c0}, {rr0}, {nc}, {nr}, patch{i}}},"
          for i, (a, cp, c0, rr0, nc, nr, words) in enumerate(patches)] or ["  {0}"]
    c.append("};")
    report.append(f"stage tiles, all areas: scroll2 {sc2['next'] - m0.SC2_FIRST} of {m0.SC2_LAST - m0.SC2_FIRST} "
                  f"codes, scroll3 {sc3['next'] - m0.SC3_FIRST} of {m0.SC3_LAST - m0.SC3_FIRST} codes")
    h = ["/* stage 1's areas: each layer as columns of rows x (code, attribute) words, from FF2 world x 0",
         " * (screen pixels: FF2 x * 3 / 2) and FF2 world y = y0 (street) / y1 (back layer) */",
         "typedef struct {",
         "    const unsigned short *sc2, *sc3;",
         "    unsigned short sc2_cols, sc2_rows, sc3_cols, sc3_rows;",
         "    short y0, y1;",
         "    const unsigned short *pal_sc2, *pal_sc3;     /* 32 palettes each */",
         "    const unsigned char *cells;                 /* collision cells ($7E:E000) */",
         "    unsigned short cells_len;",
         "    const unsigned short *win_pal;              /* street by windows: 16 palettes each (0: whole area) */",
         "    unsigned short windows;",
         "    /* colour states (FF2 loads other colours into palettes the layers use; pal_sc2 / pal_sc3",
         "     * hold state 0, a street converted by windows has none): n, then n pens (page << 9 | word in",
         "     * the page, pages 2 and 3), then each state's n colours */",
         "    const unsigned short *state_pens;",
         "    const unsigned short *state_x;              /* the camera x (FF2) from which each state holds;",
         "                                                   0: the palette cycle (type $26) picks the state */",
         "    unsigned short states;                      /* colour states (0: one) */",
         "    unsigned short cycle;                       /* palette cycle states per camera state (0: none);",
         "                                                   with state_x, state = camera state x cycle + the",
         "                                                   cycle's state (state_x per state: its camera x) */",
         "} StageArea;",
         f"#define WIN_COLS {WIN_COLS}   /* scroll2 columns in a palette window: even windows palettes 0-15, odd 16-31 */",
         f"#define STAGE_AREAS {len(dumps)}",
         "/* a background block copy ($80:A340) on the street layer, drawn: the scroll2 cells (columns of",
         " * rows x (code, attribute)) the copied block touches, from area column col, row row */",
         "typedef struct {",
         "    unsigned char area;",
         "    unsigned short src_x, src_y, dst_x, dst_y;",
         "    unsigned char width, rows;",
         "    unsigned short col, row, ncols, nrows;",
         "    const unsigned short *cells;",
         "} BgPatch;",
         f"#define STAGE_PATCHES {len(patches)}",
         "/* the line wobble's street (type $21): cells of columns col.. (ncols), rows 0.. (nrows) with",
         " * the lines above the split moved down 1-3 lines, while the street's line line0 is on screen line 0 */",
         "typedef struct {",
         "    unsigned char area;",
         "    short line0;",
         "    unsigned short col, ncols, nrows;",
         "    const unsigned short *cells[3];",
         "} StageWobble;",
         f"#define STAGE_WOBBLES {len({wb[0] for wb in wobbles})}",
         "extern const StageWobble stage_wobble[];",
         "extern const BgPatch stage_patches[];",
         "extern const StageArea stage_areas[STAGE_AREAS];",
         f"#define BLANK_SC2 0x{m0.BLANK_SC2:04x}",
         f"#define BLANK_SC3 0x{m0.BLANK_SC3:04x}"]
    c.append("const StageArea stage_areas[STAGE_AREAS] = {")
    c += entries
    c.append("};")
    return h, "\n".join(c)

