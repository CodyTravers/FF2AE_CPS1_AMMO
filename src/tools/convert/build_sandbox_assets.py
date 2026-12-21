"""Sandbox assets: FF2 stage 1's areas (build_stage_assets.py) plus every
sprite frame the recordings show, converted straight from FF2's sprite pieces,
and the data the 68000 needs.

usage: python3 -I build_sandbox_assets.py <ff2 rom> <maps dir> <out dir>
           --areas <work RAM moment of area 0> <... area 1> ... --scan <scan table>...
           [--players <character>,...]
           [--cgram <area>:<video moment>...]
           [--bgcopies <bgcopy log> --video <area>:<video moment>...] [--wobble <area>:<line>]
           [--pcycle <area>:<work RAM moment>] [--pset <area>:<camera x>:<palette set>...]
           [--moments [<moments table>]]
       (add --data-only to rewrite data.c alone)

The stage part's inputs are recorded moments of tools/rombuild/recorded/a_stage.tsv (or the table given
with --moments); their work RAM, VRAM and CGRAM are built from the ROM (tools/rombuild/grp_a_stage.py), the
CGRAM checked by --cgram under the moment's name (<moment>.cgram). The scan tables are
tools/rombuild/recorded/scan_*.tsv (tools/convert/recorded.py).

<maps dir> holds area0/, area1/, ... from render_area_map.py; each --areas
moment lies inside that area (its collision cells and camera layout).

Arcade aspect: FF2's 256-pixel picture fills a 4:3 screen, CPS-1's 384 pixels
fill the same width, so all art is widened 3/2 (FF2 x -> screen x * 3 / 2) and
the game keeps FF2's world units. Backgrounds: every area's two layers,
widened, kept whole as columns for streaming (build_stage_assets.py).

Sprites: every (graphics address, frame entry) the scan tables hold
(several --scan tables add up), main sprites (+2C, +36) and
overlays (+39, +3F) alike, plus the entries between recorded ones in each
address's entry table (fill_tables), plus with --players every frame of those
FF2 characters' entry tables and their weapon and stars overlay frames
(tools/re/ff2_player_frames.py: whole tables, not only what the recordings
show) and the characters' palette ids. FF2's pieces (from the graphics address)
are composited into the whole frame (earlier pieces in front, with the frame's
and the pieces' flips), widened, and cut into CPS-1 16x16 tiles (SNES colour 0
-> CPS pen 15, colours 1-15 -> pens 0-14; identical tiles shared) on the grid
phase that adds the fewest new tiles without more pieces (build_sprites); every
frame is drawn back from its pieces and checked against FF2's (check_frames). A frame's key is the address's index in the
sorted address table gfx_keys << 24 | the frame entry; the sandbox's
eng_gfx_alloc returns that index for FF2's key, so +2C / +39 hold it.

Palettes: FF2 draws an object with palette id +5B (overlay +63); $80:80E2
caches ids 0-$48 in the 8 CGRAM sprite palettes, copying id L's colours from
$83:F560 + L x 32 (id $48: from RAM $7E:25BD; ids $F8-$FF name a CGRAM palette
directly). Every table id seen drawn in stage 1 gets a CPS-1 sprite palette
(pal_map) with those colours; --cgram checks them against an area's CGRAM.

Writes into <out dir>: gfx.bin, assets.h / assets.c (each area's layer columns,
palettes and collision cells, the sprite palettes, pal_map, gfx_keys and the
frame table sorted by key), data.c (ROM banks $80-$87, the start object area
and globals), report.txt.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "re"))
from collections import Counter, defaultdict  # noqa: E402

import build_m0_assets as m0  # noqa: E402
from build_stage_assets import build_stage, read_copies  # noqa: E402
import recorded  # noqa: E402
from cps1_gfx import cps_colour, cps_colour_dark, encode_8_pair, encode_16  # noqa: E402
from ff2_sprites import Rom, piece_offset, s8, tile8_offset, tile_pixels  # noqa: E402
from ff2_player_frames import NAMES, all_frames, character, gfx_address  # noqa: E402
import numpy as np  # noqa: E402
from snes_ppu import palette  # noqa: E402

SPR_FIRST, SPR_LAST = m0.SPR_FIRST, m0.SPR_LAST
SC1_BLACK = m0.BOARD.first("sc1")   # scroll1: a solid tile (pen 0, black) for the band FF2 blanks at the top


PAL_TABLE = 0x83F560      # FF2's sprite colours: palette id L at $83:F560 + L x 32 ($80:80E2)
PAL_IDS = 0x48            # ids 0-$47 from the table; $48 from RAM $7E:25BD; $F8-$FF CGRAM palette id & 7
PLAYER_PAL_IDS = 0x82E814  # the characters' palette ids ($82:E814[character])
SPR_PALS = 26             # CPS-1 sprite palettes for the ids: 26-31 hold player 3's hair (26) and colours (29), the HUD (30-31)

# Hair pieces. Maki's hair and dress share FF2 colours 6-11 (CPS-1 pens 5-10,
# one dark-to-light ramp) and her palette uses all 15 pens, so no single
# palette can give the hair other colours than the dress. Her frames' hair
# pixels are found per frame (hair_labels) and drawn as pieces of their own:
# a 16x16 cell with hair and dress ramp pixels becomes two pieces at the same
# place (the hair pixels; everything else), a cell with hair and no dress ramp
# pixels is one hair piece. Pens are unchanged, so every piece drawn with the
# frame's palette shows the frame as before; hair pieces are the last
# frame_hair[i] pieces of frame i, for a hair palette (build_palettes3.py).
PLAYER_DESC = 0x8218      # the players' object descriptor (+01); their type (+03) is the FF2 character
HAIR_CHARS = (0,)         # FF2 characters whose hair gets its own pieces: Maki
HAIR_RAMP = frozenset(range(6, 12))     # FF2 colours 6-11 (pens 5-10)
_N4 = ((1, 0), (-1, 0), (0, 1), (0, -1))
_N8 = _N4 + ((1, 1), (1, -1), (-1, 1), (-1, -1))


def _components(keys, nb=_N4):
    """connected pixel sets of keys, in sorted order of their first pixel"""
    seen, out = set(), []
    for k in sorted(keys):
        if k in seen:
            continue
        seen.add(k)
        stack, mem = [k], []
        while stack:
            p = stack.pop()
            mem.append(p)
            for dx, dy in nb:
                q = (p[0] + dx, p[1] + dy)
                if q in keys and q not in seen:
                    seen.add(q)
                    stack.append(q)
        out.append(mem)
    return out


def _light(src, part):
    """share of a ramp part's pixels in the light half (FF2 colours 9-11)"""
    return sum(src[p] >= 9 for p in part) / len(part)


def _split(src, comp):
    """A ramp region where hair touches dress: erode it (4-neighbour) until it
    falls into cores of 8+ pixels with one light (>= 0.5) and one dark core,
    then give every pixel to the core nearest along the region. One part when
    no erosion up to 5 does that."""
    keys = set(comp)
    for k in range(1, 6):
        core = set(keys)
        for _ in range(k):
            core = {p for p in core if all((p[0] + dx, p[1] + dy) in core for dx, dy in _N4)}
        cores = [c for c in _components(core) if len(c) >= 8]
        light = [_light(src, c) for c in cores]
        if len(cores) >= 2 and max(light) >= 0.5 > min(light):
            break
    else:
        return [comp]
    comp_of, front = {}, []
    for n, c in enumerate(cores):
        for p in c:
            comp_of[p] = n
        front += c
    while front:
        nxt = []
        for p in front:
            for dx, dy in _N4:
                q = (p[0] + dx, p[1] + dy)
                if q in keys and q not in comp_of:
                    comp_of[q] = comp_of[p]
                    nxt.append(q)
        front = nxt
    parts = [[p for p in comp if comp_of.get(p) == n] for n in range(len(cores))]
    return [p for p in parts if p]


def _collar(src, p, maxrun=3):
    """a ramp pixel on a run of at most maxrun ramp pixels (across, down or
    diagonal) with skin (FF2 colours 1-5) at both ends"""
    for dx, dy in ((1, 0), (0, 1), (1, 1), (1, -1)):
        run, ends = 1, []
        for s in (1, -1):
            q = p
            while run <= maxrun:
                q = (q[0] + s * dx, q[1] + s * dy)
                c = src.get(q)
                if c in HAIR_RAMP:
                    run += 1
                else:
                    ends.append(c)
                    break
        if run <= maxrun and len(ends) == 2 and all(e is not None and 1 <= e <= 5 for e in ends):
            return True
    return False


def hair_labels(src):
    """The hair pixels of one frame ({(x, y): FF2 colour}): a set of the
    frame's ramp pixels (colours 6-11), or None when no part looks like hair.
      1. ramp pixels in 4-neighbour regions; a region of 30+ pixels whose light
         share is between 0.25 and 0.7 (hair and dress touching) is split
         (_split);
      2. the hair is the largest part with light share >= 0.5 (the hair is
         lit, FF2 colours 9-11; the dress mostly 6-8); parts of 30+ pixels
         with light share < 0.3 are dress;
      3. every other part goes to the nearer of the two (squared distance
         between pixels): a light part to the hair when not farther than the
         dress, a dark part only when also touching the hair (squared
         distance <= 2) or, under 10 pixels, within 3 pixels of it (the
         dress's hems, straps and the top's front are dark and lie near the
         hair);
      4. the dress's collar: hair pixels on short runs with skin at both ends
         (_collar), in 8-neighbour groups whose mean colour is below 8, are
         dress (a strand of hair lying over skin is lighter)."""
    keys = {k for k, c in src.items() if c in HAIR_RAMP}
    parts = []
    for comp in _components(keys):
        r = _light(src, comp)
        parts += _split(src, comp) if len(comp) >= 30 and 0.25 < r < 0.7 else [comp]
    lit = [p for p in parts if _light(src, p) >= 0.5]
    if not lit:
        return None
    hair = max(lit, key=len)
    dress = [p for p in parts if len(p) >= 30 and _light(src, p) < 0.3]
    hset = set(hair)
    dset = {p for d in dress for p in d}

    def dist(part, pts):
        return min((a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 for a in part for b in pts) if pts else 1 << 30

    big = {id(hair)} | {id(d) for d in dress}
    out = set(hair)
    for part in parts:
        if id(part) in big:
            continue
        dh, dd = dist(part, hset), dist(part, dset)
        if (dh <= dd) if _light(src, part) >= 0.5 else (dh <= dd and (dh <= 2 or (dh <= 9 and len(part) < 10))):
            out.update(part)
    for g in _components({p for p in out if _collar(src, p)}, _N8):
        if sum(src[p] for p in g) / len(g) < 8:
            out.difference_update(g)
    return out


def rom_palette(rom, L):
    """SNES colours 1-15 of FF2 sprite palette id L, as (r, g, b)."""
    o = Rom.off(PAL_TABLE + L * 32)
    return palette(rom.b[o:o + 32] + bytes(480))[1:16]


def frame_pixels(rom, base, entry):
    """FF2's frame as {(x, y): colour 1-15} from the feet, earlier pieces in
    front, with the frame's flips (entry byte 0 bits 6/7) and each piece's
    (word bits 13/14, XORed with the frame's) as $80:83A0 draws them."""
    fh = (rom.r8(entry) >> 6) & 1
    fv = (rom.r8(entry) >> 7) & 1
    dx, dy = s8(rom.r8(entry + 3)), s8(rom.r8(entry + 4))
    plist = rom.r16(entry + 5) | (rom.r8(entry + 7) << 16)
    src = {}
    for i in range(rom.r8(plist)):
        p = plist + 1 + i * 4
        word = rom.r16(p)
        size = 32 if word & 0x8000 else 16
        tid = word & 0xFFF
        px, py = piece_offset(rom.r8(p + 2)), piece_offset(rom.r8(p + 3))
        hf = ((word >> 13) & 1) ^ fh
        vf = ((word >> 14) & 1) ^ fv
        x0 = -dx - px - size if fh else dx + px
        y0 = -dy - py - size if fv else dy + py
        n8 = size // 8
        for ty in range(n8):
            for tx in range(n8):
                o = base + tile8_offset(tid, size, tx, ty)
                if o + 32 > len(rom.b):
                    raise IndexError(o)
                rows = tile_pixels(rom, o)
                for yy in range(8):
                    for xx in range(8):
                        c = rows[yy][xx]
                        if not c:
                            continue
                        u, v = tx * 8 + xx, ty * 8 + yy
                        if hf:
                            u = size - 1 - u
                        if vf:
                            v = size - 1 - v
                        k = (x0 + u, y0 + v)
                        if k not in src:
                            src[k] = c
    return src, fh | (fv << 1), any(rom.r16(plist + 1 + i * 4) & 0x6000 for i in range(rom.r8(plist)))


def fill_tables(rom, seen):
    """Each graphics address's frame entries form one table of 8-byte entries
    in bank $83; an entry between two recorded ones that no recording shows
    (a move the bots never made) is added when its piece list is in bank $84
    with 1-40 pieces and some word in bank $83 names it (an animation record
    or an overlay table). Returns {address: entries added}."""
    b83 = rom.b[Rom.off(0x838000):Rom.off(0x838000) + 0x8000]
    named = {b83[i] | (b83[i + 1] << 8) for i in range(len(b83) - 1)}
    by = defaultdict(set)
    for a, e in seen:
        by[a].add(e)
    added = Counter()
    for a, es in by.items():
        lo, hi = min(es), max(es)
        for e in range(lo, hi + 1, 8):
            if e in es or (e & 0xFFFF) not in named or rom.r8(e + 7) != 0x84:
                continue
            plist = rom.r16(e + 5) | (rom.r8(e + 7) << 16)
            if (plist & 0xFFFF) < 0x8000 or not 1 <= rom.r8(plist) <= 40:
                continue
            seen[(a, e)] = 0
            added[a] += 1
    return added


def frame_image(src, hair):
    """A frame widened 3/2 as numpy arrays: (X0, Y0, pens, hair mask, ramp
    mask); pens are CPS-1 pens (FF2 colour - 1, 15 = transparent), X0 the
    widened x of column 0 (screen x = FF2 x * 3 / 2: widened column X shows
    FF2 column 2X // 3), Y0 FF2's y of row 0."""
    xs = [k[0] for k in src]
    ys = [k[1] for k in src]
    X0, X1 = (min(xs) * 3) // 2, ((max(xs) + 1) * 3 + 1) // 2
    Y0, Y1 = min(ys), max(ys) + 1
    pen = np.full((Y1 - Y0, X1 - X0), 15, np.uint8)
    hm = np.zeros(pen.shape, bool)
    for X in range(X0, X1):
        x = (2 * X) // 3
        for y in range(Y0, Y1):
            c = src.get((x, y))
            if c:
                pen[y - Y0, X - X0] = c - 1
                if hair and (x, y) in hair:
                    hm[y - Y0, X - X0] = True
    ramp = (pen >= min(HAIR_RAMP) - 1) & (pen <= max(HAIR_RAMP) - 1) & ~hm
    return X0, Y0, pen, hm, ramp


def cut_cells(img, px, py):
    """The frame cut on the 16x16 grid through (px, py) (mod 16): body
    pieces [(tx, ty, 256 pen bytes)] and hair pieces. A cell with hair and
    no other ramp pixels is one hair piece; with both, the hair pixels are a
    hair piece and the rest a body piece at the same place."""
    X0, Y0, pen, hm, ramp = img
    h, w = pen.shape
    ox, oy = (X0 - px) % 16, (Y0 - py) % 16
    H, W = -(-(h + oy) // 16) * 16, -(-(w + ox) // 16) * 16

    def grid(a, fill):
        g = np.full((H, W), fill, a.dtype)
        g[oy:oy + h, ox:ox + w] = a
        return g.reshape(H // 16, 16, W // 16, 16).swapaxes(1, 2).reshape(-1, 256)
    P, HM, RM = grid(pen, 15), grid(hm, False), grid(ramp, False)
    used = (P != 15).any(1)
    has_hair = HM.any(1)
    has_dress = RM.any(1)
    cw = W // 16
    tx0, ty0 = X0 - ox, Y0 - oy
    body, hairp = [], []
    for i in np.flatnonzero(used):
        tx, ty = tx0 + (i % cw) * 16, ty0 + (i // cw) * 16
        if not has_hair[i]:
            body.append((tx, ty, P[i].tobytes()))
        elif not has_dress[i]:
            hairp.append((tx, ty, P[i].tobytes()))
        else:
            body.append((tx, ty, np.where(HM[i], 15, P[i]).astype(np.uint8).tobytes()))
            hairp.append((tx, ty, np.where(HM[i], P[i], 15).astype(np.uint8).tobytes()))
    return body, hairp


def build_sprites(rom, gfx, scan, report, extra=()):
    """Every (graphics address, frame entry) the recordings show plus extra
    (ff2_player_frames.py: the players' whole tables), composited, widened
    and cut into CPS-1 16x16 tiles; the hair characters' (HAIR_CHARS) main
    graphics addresses get hair pieces, last in each frame.

    The tile grid: each frame (in key order) is cut on the 16x16 grid phase
    (x, y mod 16) that adds the fewest tiles not yet in the region, then the
    fewest pieces, among the phases giving no more pieces than the grid
    through the frame's top left corner (the plain cut). Returns (address
    table, frames: (key, pieces, hair pieces))."""
    seen = Counter()
    for (addr, entry, kind), n in scan["frames"].items():
        seen[(addr, entry)] += n
    filled = fill_tables(rom, seen)
    report.append(f"frame entries between recorded ones of the same graphics address (8-byte steps, "
                  f"piece list in bank $84, named by a word in bank $83), added: "
                  + ", ".join(f"${a:06X} {n}" for a, n in sorted(filled.items())))
    added = Counter()
    for k in extra:
        if k not in seen:
            seen[k] = 0
            added[k[0]] += 1
    if extra:
        report.append("player frame tables (ff2_player_frames.py), frames added: "
                      + ", ".join(f"${a:06X} {n}" for a, n in sorted(added.items())))
    addrs = sorted({a for a, _ in seen})
    index = {a: i for i, a in enumerate(addrs)}
    hair_addrs = {a for (d, typ, kind, a) in scan["keys"] if d == PLAYER_DESC and kind == 0 and typ in HAIR_CHARS}
    hair_addrs |= {gfx_address(rom, c) for c in HAIR_CHARS}
    code = SPR_FIRST
    tiles = {}
    frames = []
    bad = Counter()
    flipped_frames = flipped_pieces = 0
    hair_notes, no_hair = [], []
    plain_pieces = phased = more_pieces = 0
    images = {}

    def tile_code(pix):
        nonlocal code
        if pix not in tiles:
            if code <= SPR_LAST:
                m0.BOARD.put(gfx, "spr", code, encode_16([list(pix[r * 16:r * 16 + 16]) for r in range(16)]))
            tiles[pix] = code
            code += 1
        return tiles[pix]

    for addr, entry in sorted(seen):
        if (addr & 0xFFFF) < 0x8000:
            bad["address below $8000"] += 1
            continue
        try:
            src, fflip, pflip = frame_pixels(rom, Rom.off(addr), entry)
        except IndexError:
            bad["pieces outside the ROM"] += 1
            continue
        flipped_frames += bool(fflip)
        flipped_pieces += bool(pflip)
        hair = None
        if addr in hair_addrs and src:
            hair = hair_labels(src)
            if hair is None:
                no_hair.append(entry)
        pieces, hair_pieces = [], []
        if src:
            img = frame_image(src, hair)
            images[(addr, entry)] = img
            X0, Y0 = img[0], img[1]
            b0, h0 = cut_cells(img, X0, Y0)
            limit = len(b0) + len(h0)
            best = None
            for py in range(16):
                for px in range(16):
                    b, hp = cut_cells(img, px, py)
                    n = len(b) + len(hp)
                    if n > limit:
                        continue
                    new = len({t for _, _, t in b + hp} - tiles.keys())
                    k = (new, n, (py - Y0) % 16, (px - X0) % 16)
                    if best is None or k < best[0]:
                        best = (k, b, hp)
            _, b, hp = best
            plain_pieces += limit
            phased += best[0][2] != 0 or best[0][3] != 0
            more_pieces += best[0][1] > limit
            pieces = [(tx, ty, tile_code(t)) for tx, ty, t in b]
            hair_pieces = [(tx, ty, tile_code(t)) for tx, ty, t in hp]
        if hair:
            hair_notes.append(f"${entry & 0xFFFF:04X} {len(hair)}/{len(hair_pieces)}")
        frames.append(((index[addr] << 24) | (entry & 0xFFFFFF), pieces + hair_pieces, len(hair_pieces)))
    check_frames(frames, addrs, images, {c: t for t, c in tiles.items()}, report)
    once = sum(1 for v in seen.values() if v == 1)
    unseen = sum(1 for v in seen.values() if v == 0)
    report.append(f"sprites: {len(frames)} frames (graphics address, frame entry) from {len(addrs)} graphics "
                  f"addresses ({unseen} added from the tables); {once} seen in one recorded frame only; skipped {dict(bad)}")
    report.append(f"sprite frames with a frame flip: {flipped_frames}; with flipped pieces: {flipped_pieces}")
    report.append(f"sprite tiles: {code - SPR_FIRST} of {SPR_LAST + 1 - SPR_FIRST}; "
                  f"{sum(len(p) for _, p, _ in frames)} pieces")
    most = max(frames, key=lambda f: len(f[1]))
    report.append(f"sprite tile grid: {phased} of {len(frames)} frames cut on another phase than their top left "
                  f"corner; pieces {sum(len(p) for _, p, _ in frames)} against {plain_pieces} for the top-left cut "
                  f"({more_pieces} frames with more: none allowed); most pieces in a frame: {len(most[1])} "
                  f"(key {most[0]:08x})")
    report.append(f"hair pieces (graphics addresses {', '.join(f'${a:06X}' for a in sorted(hair_addrs))}): "
                  f"{len(hair_notes)} frames, {sum(h for _, _, h in frames)} hair pieces; per frame entry "
                  f"(bank $83) hair pixels / hair pieces: " + ", ".join(hair_notes)
                  + (f"; no hair found in {', '.join(f'${e:06X}' for e in no_hair)}" if no_hair else ""))
    report.append("graphics addresses: " + ", ".join(f"{i}=${a >> 16:02X}:{a & 0xFFFF:04X}" for i, a in enumerate(addrs)))
    if code > SPR_LAST + 1:
        print("\n".join(report))
        raise SystemExit(f"sprite graphics region full: {code - SPR_FIRST} tiles for {SPR_LAST + 1 - SPR_FIRST} codes")
    return addrs, frames


def check_frames(frames, addrs, images, pix_of, report):
    """Every frame drawn back from its pieces (pens of the tiles in the
    region) equals the widened FF2 frame, and its hair pieces cover exactly
    the hair pixels."""
    bad = []
    for key, pieces, nh in frames:
        a, e = addrs[key >> 24], 0x800000 | (key & 0xFFFFFF)
        img = images.get((a, e))
        if img is None:
            if pieces:
                bad.append(key)
            continue
        X0, Y0, pen, hm, _ = img
        h, w = pen.shape
        out = np.full((h + 64, w + 64), 15, np.uint8)
        hout = np.zeros(out.shape, bool)
        bout = np.zeros(out.shape, bool)
        for n, (tx, ty, cd) in enumerate(pieces):
            t = np.frombuffer(pix_of[cd], np.uint8).reshape(16, 16)
            x, y = tx - X0 + 32, ty - Y0 + 32
            view = out[y:y + 16, x:x + 16]
            if ((t != 15) & (view != 15)).any():
                bad.append(key)
            m = t != 15
            view[m] = t[m]
            (hout if n >= len(pieces) - nh else bout)[y:y + 16, x:x + 16] |= m
        inner = out[32:32 + h, 32:32 + w]
        if (inner != pen).any() or (out != 15).sum() != (inner != 15).sum() or \
                (hm & ~hout[32:32 + h, 32:32 + w]).any() or (hm & bout[32:32 + h, 32:32 + w]).any():
            bad.append(key)
    report.append(f"sprite frames drawn back from their pieces and compared with FF2's widened frame: "
                  f"{len(frames) - len(set(bad))} of {len(frames)} equal"
                  + (f"; differ: {', '.join(f'{k:08x}' for k in sorted(set(bad))[:20])}" if bad else ""))
    if bad:
        print("\n".join(report))
        raise SystemExit("sprite frames do not draw back to FF2's")


def build_palettes(rom, scan, report, cgrams, chars=()):
    """FF2's sprite palette ids (+5B, +63) seen drawn in stage 1 -> CPS-1
    sprite palettes 0-31, colours from FF2's table at $83:F560."""
    ids = Counter()
    by_area = defaultdict(set)
    for (kind, L, typ, area), n in scan["pals"].items():
        if kind in (0, 1):
            ids[L] += n
            by_area[area].add(L)
    flashes = sorted({(L, typ) for (kind, L, typ, area) in scan["pals"] if kind == 2})
    direct = sorted(L for L in ids if L >= 0xF8 or L == PAL_IDS)
    for c in chars:                      # the characters' own ids ($82:E814), drawn or not
        L = rom.r8(PLAYER_PAL_IDS + c)
        if L not in ids:
            report.append(f"palette id ${L:02X} ({NAMES[c]}'s, $82:E814) added: not drawn in the recordings")
            ids[L] = 0
    cached = sorted(L for L in ids if L < PAL_IDS)
    odd = sorted(L for L in ids if PAL_IDS < L < 0xF8)
    report.append(f"sprite palette ids drawn: {len(ids)} ({', '.join(f'${L:02X}' for L in sorted(ids))}); "
                  f"per area: " + "; ".join(f"{a}: {len(v)}" for a, v in sorted(by_area.items())))
    report.append(f"palette ids drawn with +5B other than +2D (id, type): {[(f'${L:02X}', f'${t:02X}') for L, t in flashes]}")
    if direct or odd:
        report.append(f"palette ids not from the table (not converted): RAM $7E:25BD or direct CGRAM {direct}, "
                      f"outside the cache {odd}")
    if len(cached) > SPR_PALS:
        raise SystemExit(f"{len(cached)} palette ids: more than the {SPR_PALS} CPS-1 sprite palettes before "
                         f"the sandbox's own (player 3's hair and colours, the HUD)")
    report.append(f"CPS-1 sprite palettes from the ids: 0-{len(cached) - 1} of 0-{SPR_PALS - 1}; second-player ids "
                  f"of a shared character ($43-$45, $82:9FAC) not given one (build_palettes3.py's player_pal)")
    pal_map = [0xFF] * 256
    obj_pal = []
    for i, L in enumerate(cached):
        pal_map[L] = i
        obj_pal += [cps_colour_dark(c) for c in rom_palette(rom, L)] + [0]
    obj_pal += [0] * (512 - len(obj_pal))
    for area, path in cgrams:            # the dumps' CGRAM sprite palettes against the table
        cg = palette(open(path, "rb").read())
        found = [L for L in sorted(by_area.get(area, ())) if L < PAL_IDS and
                 any(cg[128 + p * 16 + 1:128 + p * 16 + 16] == rom_palette(rom, L) for p in range(8))]
        report.append(f"area {area} CGRAM {os.path.basename(path)}: {len(found)} of the area's "
                      f"{len(by_area.get(area, ()))} palette ids hold the $83:F560 colours "
                      f"({', '.join(f'${L:02X}' for L in found)}); every sprite palette there: "
                      + ", ".join(f"{p}=" + ("/".join(f"${L:02X}" for L in range(PAL_IDS)
                                                      if cg[128 + p * 16 + 1:128 + p * 16 + 16] == rom_palette(rom, L)) or "?")
                                  for p in range(8)))
    return pal_map, obj_pal


def c_bytes(name, data):
    lines = [f"const unsigned char {name}[{len(data)}] = {{"]
    for i in range(0, len(data), 24):
        lines.append("  " + ",".join(str(b) for b in data[i:i + 24]) + ",")
    lines.append("};")
    return "\n".join(lines)


def write_data(rom, out):
    """data.c: ROM banks $80-$87 (the game's start state is game/sandbox/start_state.h)"""
    d = ['#include "assets.h"',
         c_bytes("ff2_data", b"".join(rom.b[Rom.off(a):Rom.off(a) + 0x8000]
                                      for a in range(0x808000, 0x888000, 0x10000)))]
    open(os.path.join(out, "data.c"), "w").write("\n".join(d) + "\n")


def rom_moments(rom_path, table):
    """The stage part's inputs: (read, tmp). read("wram:<moment>" / "vram:..." / "cgram:...") builds the
    moment from the ROM (tools/rombuild/grp_a_stage.py); tmp(moment) writes its CGRAM to a scratch file
    <moment>.cgram for build_palettes' report and returns the path."""
    import atexit
    import shutil
    import tempfile
    sys.path.insert(0, os.path.join(HERE, "..", "rombuild"))
    import ff2_image as fi
    import grp_a_stage as gs
    grom = fi.load_rom(rom_path)
    t = gs.load(table or gs.TABLE)
    made = {}
    build = {"wram": gs.wram, "vram": gs.vram, "cgram": gs.cgram}
    scratch = tempfile.mkdtemp(prefix="grp_a_")
    atexit.register(shutil.rmtree, scratch, True)

    def read(key):
        if key not in made:
            kind, name = key.split(":", 1)
            made[key] = build[kind](grom, t[name])
        return made[key]

    def tmp(name):
        path = os.path.join(scratch, name + ".cgram")
        open(path, "wb").write(read("cgram:" + name))
        return path
    return read, tmp


def main():
    args = sys.argv[1:]
    rom_path, maps, out = args[:3]
    opts, cur = {}, None
    for a in args[3:]:
        if a.startswith("--"):
            cur = opts.setdefault(a, [])
        elif cur is not None:
            cur.append(a)
    area_dumps = opts.get("--areas", [])
    cgrams = [(int(a.split(":", 1)[0]), a.split(":", 1)[1]) for a in opts.get("--cgram", [])]
    os.makedirs(out, exist_ok=True)
    rom = Rom(rom_path)
    if "--data-only" in args:                        # data.c only (ROM banks)
        write_data(rom, out)
        return
    # the stage part's inputs: recorded moments, from the ROM
    read, tmp = rom_moments(rom_path, (opts.get("--moments") or [None])[0])
    area_dumps = ["wram:" + n for n in area_dumps]
    cgrams = [(a, tmp(n)) for a, n in cgrams]
    gfx = m0.BOARD.new_gfx()
    report = []
    solid = [[0] * 8 for _ in range(8)]
    m0.BOARD.put(gfx, "sc1", SC1_BLACK, encode_8_pair(solid, solid))

    copies = read_copies(opts["--bgcopies"][0]) if "--bgcopies" in opts else None
    video = {int(v.split(":", 1)[0]): tuple(v.split(":", 1)[1].split(",")) for v in opts.get("--video", [])}
    video = {a: ("vram:" + v[0], "cgram:" + v[0]) for a, v in video.items()}
    wobble = {int(v.split(":")[0]): int(v.split(":")[1]) for v in opts.get("--wobble", [])}
    pstates = {}
    # FF2's palette set loads (level script op $85, $80:8E32): set n is 192 bytes from $7F:8000 + 192 n of
    # the area's work RAM into BG palettes 2-7, from the camera x on; palettes 0-1 from the area's
    # video moment's CGRAM (else the work RAM's buffer at $203E)
    psets = {}
    for v in opts.get("--pset", []):                # area:camera x:set
        a, cx, n = (int(t) for t in v.split(":"))
        raw = read(area_dumps[a])
        cg = bytearray(read(video[a][1]) if a in video else raw[0x203E:0x223E])
        cg[64:256] = raw[0x18000 + 192 * n:0x18000 + 192 * (n + 1)]
        psets.setdefault(a, []).append((cx, bytes(cg)))
    pcycle, cycle_x = {}, {}
    for v in opts.get("--pcycle", []):              # area:work RAM moment holding the cycle's colour sets ($7F:83C0)
        a, path = v.split(":", 1)
        a = int(a)
        raw = read("wram:" + path)
        if a in psets:
            bases = sorted(psets.pop(a))
            cycle_x[a] = [cx for cx, _ in bases]
        else:
            bases = [(0, read(video[a][1]))]
        for _, base in bases:                         # per set (camera state), its cycle states
            for src in (0x83C0, 0x8400, 0x8440):      # state (src - $83C0) / $40: palettes 2 and 6 ($81:F0A6)
                cg = bytearray(base)
                cg[64:96] = raw[0x10000 + src:0x10000 + src + 32]
                cg[192:224] = raw[0x10000 + src + 32:0x10000 + src + 64]
                pcycle.setdefault(a, []).append(palette(bytes(cg)))
    for a, sts in psets.items():                     # no cycle: camera states (the street by windows)
        pstates.setdefault(a, []).extend((cx, palette(cg)) for cx, cg in sts)
    stage_h, stage_c = build_stage(gfx, maps, area_dumps, report, copies, video, wobble, pstates, pcycle,
                                   cycle_x, read)

    scan = None
    for path in opts["--scan"]:                     # several scans add up
        part = recorded.load_scan(path)
        if scan is None:
            scan = part
        else:
            for k in ("frames", "pals", "keys", "stats"):
                scan[k].update(part[k])
    chars = tuple(int(c) for c in opts["--players"][0].split(",")) if opts.get("--players") else ()
    extra = all_frames(rom, chars) if chars else ()
    for c in chars:
        ch = character(rom, c)
        t = ch["table"]
        report.append(f"player frames, {NAMES[c]}: graphics ${ch['gfx']:06X}, entry table ${t[0]:06X}-${t[-1]:06X} "
                      f"({len(t)} frames, {sum(e in ch['reached'] for e in t)} named by its animations), "
                      f"{len(ch['overlays'])} weapon and stars overlay frames ($99:B400)")
    for k, v in sorted(scan["stats"].items()):
        report.append(f"scan: {k}: {v}")
    keys = defaultdict(Counter)
    for (desc, typ, kind, addr), n in scan["keys"].items():
        keys[(desc, typ, kind)][addr] += n
    report.append("graphics address per object kind (descriptor, type, main/overlay): " + "; ".join(
        f"${d:04X}/${t:02X}/{k}: " + ", ".join(f"${a:06X} x{n}" for a, n in c.most_common())
        for (d, t, k), c in sorted(keys.items())))
    gfx_keys, frames = build_sprites(rom, gfx, scan, report, extra)
    pal_map, obj_pal = build_palettes(rom, scan, report, cgrams, chars)
    open(os.path.join(out, "gfx.bin"), "wb").write(gfx)

    h = ["/* Generated by tools/convert/build_sandbox_assets.py from your own FF2 ROM. */",
         "#ifndef SANDBOX_ASSETS_H", "#define SANDBOX_ASSETS_H",
         "typedef struct { short dx, dy; unsigned short code; } Piece;",
         "typedef struct { unsigned long key; unsigned short count; const Piece *pieces; } Frame;",
         "extern const unsigned short palette_obj[512];   /* CPS-1 sprite palettes: FF2's ids in pal_map */",
         "extern const unsigned char pal_map[256];        /* FF2 sprite palette id -> CPS-1 palette, 0xFF none */",
         f"#define GFX_KEYS {len(gfx_keys)}",
         "extern const unsigned long gfx_keys[GFX_KEYS];  /* FF2 graphics addresses, sorted: a frame key's top byte */",
         f"#define FRAME_COUNT {len(frames)}",
         "extern const Frame frames[FRAME_COUNT];        /* sorted by key = address index << 24 | frame entry */",
         "extern const unsigned char frame_hair[FRAME_COUNT];  /* frames[i]'s last frame_hair[i] pieces are hair */",
         f"#define SC1_BLACK 0x{SC1_BLACK:04x}   /* scroll1 code of a solid pen-0 tile */",
         *stage_h,
         "#define PRIORITY_MASKS { " + ", ".join(f"0x{v:04x}" for v in m0.PRIORITY_MASKS) + " }",
         "extern const unsigned char ff2_data[0x40000];        /* ROM banks $80-$87 */",
         "#endif"]
    open(os.path.join(out, "assets.h"), "w").write("\n".join(h) + "\n")

    c = ['#include "assets.h"', stage_c, m0.c_words("palette_obj", obj_pal),
         "const unsigned char pal_map[256] = {"]
    c += ["  " + ",".join(str(v) for v in pal_map[i:i + 32]) + "," for i in range(0, 256, 32)]
    c += ["};", "const unsigned long gfx_keys[GFX_KEYS] = {"]
    c += ["  " + ", ".join(f"0x{a:06x}UL" for a in gfx_keys[i:i + 8]) + "," for i in range(0, len(gfx_keys), 8)]
    c.append("};")
    for i, (key, pieces, _) in enumerate(frames):
        c.append(f"static const Piece f{i}[{max(1, len(pieces))}] = {{")
        c += [f"  {{{dx}, {dy}, 0x{cd:04x}}}," for dx, dy, cd in pieces] or ["  {0, 0, 0},"]
        c.append("};")
    c.append("const Frame frames[FRAME_COUNT] = {")
    c += [f"  {{0x{key:08x}UL, {len(p)}, f{i}}}," for i, (key, p, _) in enumerate(frames)]
    c.append("};")
    c.append("const unsigned char frame_hair[FRAME_COUNT] = {")
    c += ["  " + ",".join(str(h) for _, _, h in frames[i:i + 32]) + "," for i in range(0, len(frames), 32)]
    c.append("};")
    open(os.path.join(out, "assets.c"), "w").write("\n".join(c) + "\n")

    write_data(rom, out)
    open(os.path.join(out, "report.txt"), "w").write("\n".join(report) + "\n")
    print("\n".join(report))


if __name__ == "__main__":
    main()
