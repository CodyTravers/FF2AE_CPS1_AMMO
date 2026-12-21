"""CPS-1 graphics encoding, following MAME's gfx_cps1 layouts (cps1.cpp).

The "logical" graphics region is what MAME sees after ROM_LOAD64_WORD
interleaving. All tile types use 4 bitplanes; plane byte order within each
32-bit group is bit0, bit1, bit2, bit3 (MAME planes {24,16,8,0}), and the
leftmost pixel is the most significant bit of each byte. Pen 15 is transparent.

  16x16 (sprites, scroll 2): 128 bytes, row stride 8 bytes, pixels 0-7 in
        bytes 0-3, pixels 8-15 in bytes 4-7.
  8x8   (scroll 1): 64-byte unit holding two tiles; even tilemap columns use
        bytes 0-3 of each 8-byte row, odd columns bytes 4-7 (MAME gfxset =
        bit 5 of the tile index).
  32x32 (scroll 3): 512 bytes, row stride 16 bytes.
"""

TRANSPARENT = 15


def _pack8(pixels8):
    """8 pixel indices -> 4 bytes (planes 0..3)."""
    out = bytearray(4)
    for plane in range(4):
        v = 0
        for p in pixels8:
            v = (v << 1) | ((p >> plane) & 1)
        out[plane] = v
    return out


def encode_16(tile):
    """tile: 16 rows of 16 pen indices -> 128 bytes."""
    out = bytearray()
    for row in tile:
        out += _pack8(row[:8]) + _pack8(row[8:])
    return bytes(out)


def encode_32(tile):
    out = bytearray()
    for row in tile:
        for g in range(4):
            out += _pack8(row[g * 8:g * 8 + 8])
    return bytes(out)


def encode_8_pair(left, right):
    """Two 8x8 tiles (even-column, odd-column) -> one 64-byte unit."""
    out = bytearray()
    for y in range(8):
        out += _pack8(left[y]) + _pack8(right[y])
    return bytes(out)


def cps_colour(rgb, brightness=0xF):
    """(r, g, b) 0-255 -> CPS-1 palette word (brightness, R, G, B nibbles)."""
    r, g, b = (c >> 4 for c in rgb)
    return (brightness << 12) | (r << 8) | (g << 4) | b


def dark_level(rgb):
    """True for a colour below CPS-1's first 4-bit step that is not black (every component under 16: an FF2
    channel of 1, 8 / 255, with the others 0 or 1), which cps_colour's 4 bits make black"""
    return 0 < max(rgb) < 16


def cps_colour_dark(rgb):
    """cps_colour, except a dark_level colour: pen 1 in the components at half the brightest or more and the
    brightness nibble whose level comes nearest the brightest (MAME's and the board's level: n x $11 x ($0F + 2 x
    brightness) / $2D; SNES 1 (8) -> brightness 3, 7.9), as build_ending_pics.dark_word"""
    v = max(rgb)
    if not 0 < v < 16:
        return cps_colour(rgb)
    b = max(0, min(15, round((v * 0x2D / 17 - 0x0F) / 2)))
    return (b << 12) | sum(1 << s for ch, s in zip(rgb, (8, 4, 0)) if 2 * ch >= v)


def split_rom64(gfx, count=4):
    """Undo ROM_LOAD64_WORD: ROM k gets bytes 8n+2k and 8n+2k+1."""
    roms = [bytearray(len(gfx) // 4) for _ in range(count)]
    for n in range(len(gfx) // 8):
        for k in range(count):
            roms[k][2 * n:2 * n + 2] = gfx[8 * n + 2 * k:8 * n + 2 * k + 2]
    return [bytes(r) for r in roms]


def word_swap(data):
    """Undo ROM_LOAD16_WORD_SWAP: swap each byte pair."""
    b = bytearray(data)
    b[0::2], b[1::2] = data[1::2], data[0::2]
    return bytes(b)


def tile_key(tile):
    return tuple(tuple(r) for r in tile)


def flips(tile):
    """(key, flipx, flipy) for the four orientations of a tile."""
    h = [list(reversed(r)) for r in tile]
    v = list(reversed(tile))
    hv = [list(reversed(r)) for r in v]
    return [(tile_key(tile), 0, 0), (tile_key(h), 1, 0), (tile_key(v), 0, 1), (tile_key(hv), 1, 1)]


class PaletteSet:
    """Assigns each block's colour set to one of up to `limit` 15-colour palettes."""

    def __init__(self, limit=32):
        self.pals = []  # list of lists of rgb
        self.limit = limit

    def place(self, colours):
        colours = set(colours)
        best = None
        for i, p in enumerate(self.pals):
            union = set(p) | colours
            if len(union) <= 15 and (best is None or len(union) < best[1]):
                best = (i, len(union))
        if best is None:
            if len(self.pals) >= self.limit:
                raise ValueError("out of palettes")
            self.pals.append([])
            best = (len(self.pals) - 1, len(colours))
        p = self.pals[best[0]]
        for c in sorted(colours):
            if c not in p:
                p.append(c)
        return best[0]

    def pen(self, pal_index, rgb):
        return self.pals[pal_index].index(rgb)

    def words(self, pal_index):
        p = self.pals[pal_index]
        return [cps_colour(c) for c in p] + [0] * (16 - len(p))


def _d2(a, b):
    return sum((x - y) ** 2 for x, y in zip(a, b))


def optimize_palettes(colour_sets, limit=32, size=15, weights=None):
    """Pack colour sets into at most `limit` palettes of `size` colours.

    1. Keep only maximal sets; merge pairs whose union fits, cheapest first.
    2. While over the limit, merge the pair whose union, reduced to `size`
       colours, loses the least (sum of squared RGB distance of dropped colours
       to their nearest kept colour).
    Ties go to the first pair (i, j) in order. Pair costs are kept in a matrix
    and only the merged palette's row and column are recomputed after a merge.
    With `weights` (colour -> pixel count) a dropped colour costs its
    distance times its weight, so the colours that cover the most pixels (the
    flat areas, whose tile edges would show) are the ones kept exact.
    Returns a list of colour lists.
    """
    import numpy as np
    sets = {frozenset(s) for s in colour_sets if s}
    sets = [set(s) for s in sets if not any(s < t for t in sets)]
    pals = sets

    def fit_cost(a, b):
        u = len(a | b)
        return u - max(len(a), len(b)) if u <= size else np.inf

    def matrix(cost):
        n = len(pals)
        m = np.full((n, n), np.inf)
        for i in range(n):
            for j in range(i + 1, n):
                m[i, j] = cost(pals[i], pals[j])
        return m

    def update(m, i, cost):
        for k in range(len(pals)):
            if k < i:
                m[k, i] = cost(pals[k], pals[i])
            elif k > i:
                m[i, k] = cost(pals[i], pals[k])

    m = matrix(fit_cost)
    while len(pals) > 1:
        flat = int(np.argmin(m))
        i, j = divmod(flat, len(pals))
        if not np.isfinite(m[i, j]):
            break
        pals[i] |= pals.pop(j)
        m = np.delete(np.delete(m, j, 0), j, 1)
        update(m, i, fit_cost)

    keeps = {}

    def merge_cost(a, b):
        union = a | b
        if len(union) <= size:
            keeps[(frozenset(a), frozenset(b))] = union
            return 0
        r = reduce_colours(union, size, weights)
        keeps[(frozenset(a), frozenset(b))] = set(r.values())
        return sum(_d2(c, r[c]) * (weights.get(c, 1) if weights else 1) for c in union)

    if len(pals) > limit:
        m = matrix(merge_cost)
    while len(pals) > limit:
        flat = int(np.argmin(m))
        i, j = divmod(flat, len(pals))
        keep = keeps[(frozenset(pals[i]), frozenset(pals[j]))]
        pals[i] = set(keep)
        pals.pop(j)
        m = np.delete(np.delete(m, j, 0), j, 1)
        update(m, i, merge_cost)
    return [sorted(p) for p in pals]


def best_palette(colours, pals, weights=None):
    """Index of the palette that maps `colours` with the least error (each
    colour's error times its weight, when given), and the map."""
    best = None
    for i, p in enumerate(pals):
        m = {c: min(p, key=lambda k: _d2(c, k)) for c in colours}
        err = sum(_d2(c, m[c]) * (weights.get(c, 1) if weights else 1) for c in colours)
        if best is None or err < best[0]:
            best = (err, i, m)
    return best[1], best[2], best[0]


def reduce_colours(block_colours, n=15, weights=None):
    """Map a colour set larger than n onto n of its members (nearest by RGB).
    With `weights` (colour -> pixel count) the colour dropped each time is the
    one whose weight times its distance to the nearest other is least."""
    cols = sorted(block_colours)
    keep = list(cols)
    while weights and len(keep) > n:
        best = None
        for i, k in enumerate(keep):
            d = min(_d2(k, o) for j, o in enumerate(keep) if j != i) * weights.get(k, 1)
            if best is None or d < best[0]:
                best = (d, i)
        keep.pop(best[1])
    while len(keep) > n:
        best = None
        for i in range(len(keep)):
            for j in range(i + 1, len(keep)):
                d = sum((a - b) ** 2 for a, b in zip(keep[i], keep[j]))
                if best is None or d < best[0]:
                    best = (d, j)
        keep.pop(best[1])
    mapping = {}
    for c in cols:
        mapping[c] = min(keep, key=lambda k: sum((a - b) ** 2 for a, b in zip(c, k)))
    return mapping
