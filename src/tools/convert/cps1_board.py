"""CPS-1 graphics board profiles: where each layer's tile codes live in the graphics region.

The asset builders take the profile from CPS1_BOARD (ffightae | megaman; DEFAULT, megaman, when unset)
and write every tile through it, so the profile alone decides the region's size and the codes
each layer may use.

MAME (cps1_v.cpp, gfxrom_bank_mapper) turns a tile code into 64-byte units (sprites and scroll2
code << 1, scroll1 code << 0, scroll3 code << 3), finds the first mapper range of that layer type
holding the unit and reads the bank's bytes at unit * 64. Both profiles here map units to bytes
one to one (byte = code * tile bytes), so gfx_offset is the identity inside a layer's ranges.

ffightae: mapper S224B, 2 MB (one bank, 0x8000 units):
  sprites  units 0x0000-0x43ff  codes 0x0000-0x21ff
  scroll1  units 0x4400-0x4bff  codes 0x4400-0x4bff
  scroll3  units 0x4c00-0x5fff  codes 0x0980-0x0bff
  scroll2  units 0x6000-0x7fff  codes 0x3000-0x3fff
megaman: mapper RCM63B, 8 MB (four banks of 0x8000 units), every layer type in every bank.
  The first 2 MB keep S224B's split (the home ranges: the same codes, the same bytes), so the
  assets of both profiles agree code for code and byte for byte there. The other 6 MB (units
  0x8000-0x1ffff) are split into one extension range a layer:
  scroll1  units 0x08000-0x087ff  codes 0x8000-0x87ff   (128 KB; scroll1 codes are 16-bit:
                                                          units below 0x10000, the first 4 MB)
  sprites  units 0x08800-0x0bfff  codes 0x4400-0x5fff   (896 KB)
  scroll1  units 0x0c000-0x0cfff  codes 0xc000-0xcfff   (256 KB, a second scroll1 range: the cards)
  scroll3  units 0x0d000-0x0ffff  codes 0x1a00-0x1fff   (768 KB, a second scroll3 range: stage 5's water)
  scroll2  units 0x10000-0x19fff  codes 0x8000-0xcfff   (2.5 MB)
  scroll3  units 0x1a000-0x1ffff  codes 0x3400-0x3fff   (1.5 MB; scroll3 codes are masked to
                                                          14 bits, get_tile2_info)
  The split is this profile's choice, not the mapper's: RCM63B accepts any layer's code in any
  bank, so moving a boundary only changes EXT below.

Each layer's last home code stays the blank tile (never written, all pens 15): scroll1 0x4bff,
scroll2 0x3fff, scroll3 0x0bff; sprites keep 0x21ff as their home limit.
"""
import os

LAYERS = ("spr", "sc1", "sc2", "sc3")
TILE_BYTES = {"spr": 128, "sc1": 64, "sc2": 128, "sc3": 512}
UNIT_SHIFT = {"spr": 1, "sc1": 0, "sc2": 1, "sc3": 3}   # code -> 64-byte units (gfxrom_bank_mapper)
NAMES = {"spr": "sprites", "sc1": "scroll1", "sc2": "scroll2", "sc3": "scroll3"}

HOME = {"spr": (0x0000, 0x21FF), "sc1": (0x4400, 0x4BFF), "sc2": (0x3000, 0x3FFF), "sc3": (0x0980, 0x0BFF)}
EXT = {"spr": (0x4400, 0x5FFF), "sc1": (0x8000, 0x87FF), "sc2": (0x8000, 0xCFFF), "sc3": (0x3400, 0x3FFF)}
EXT2 = {"sc1": (0xC000, 0xCFFF),   # scroll1's second extension range (the later stages' cards and clears)
        "sc3": (0x1A00, 0x1FFF)}   # scroll3's (stage 5's water in its sway patterns)
CODE_MASK = {"spr": 0xFFFF, "sc1": 0xFFFF, "sc2": 0xFFFF, "sc3": 0x3FFF}

DEFAULT = "megaman"


class Board:
    def __init__(self, name, mapper, gfx_size, ranges):
        self.name, self.mapper, self.gfx_size = name, mapper, gfx_size
        self.ranges = ranges                       # layer -> [(first code, last code), ...], home first
        self.home = {k: v[0] for k, v in ranges.items()}
        self.blank = {k: v[0][1] for k, v in ranges.items()}

    def first(self, layer):
        return self.home[layer][0]

    def last(self, layer):
        """The home range's last code (the blank tile for the scroll layers)."""
        return self.home[layer][1]

    def gfx_offset(self, layer, code):
        """Byte offset of a tile code in the graphics region; ValueError for a code no range holds."""
        for a, b in self.ranges[layer]:
            if a <= code <= b:
                o = ((code & CODE_MASK[layer]) << UNIT_SHIFT[layer]) * 64
                assert o + TILE_BYTES[layer] <= self.gfx_size
                return o
        raise ValueError(f"{self.name}: {NAMES[layer]} code 0x{code:04x} is outside every range")

    def put(self, gfx, layer, code, data):
        """Write one tile's bytes at its code. On a board with scroll1 extension ranges every scroll1
        unit holds one tile twice (Sc1Tiles)."""
        n = TILE_BYTES[layer]
        assert len(data) == n, (layer, len(data))
        if layer == "sc1" and self.sc1_ext():
            assert all(data[r * 8:r * 8 + 4] == data[r * 8 + 4:r * 8 + 8] for r in range(8)), \
                f"scroll1 code 0x{code:04x}: the unit's halves differ"
        o = self.gfx_offset(layer, code)
        gfx[o:o + n] = data

    def sc1_ext(self):
        """scroll1's extension ranges (none on a one-bank board)"""
        return self.ranges["sc1"][1:]

    def sc1_ext_code(self, i, end=False):
        """the i-th code of scroll1's extension ranges taken in turn (end: i may be one past the last)"""
        for a, b in self.sc1_ext():
            if i <= b - a:
                return a + i
            i -= b - a + 1
        if end and i == 0:
            return self.sc1_ext()[-1][1] + 1
        raise SystemExit("scroll1 extension ranges full")

    def sc1_ext_index(self, code):
        """a code's place in scroll1's extension ranges taken in turn (a range's end + 1: the next one's start)"""
        i = 0
        for a, b in self.sc1_ext():
            if a <= code <= b + 1:
                return i + code - a
            i += b - a + 1
        raise ValueError(f"scroll1 code 0x{code:04x} is outside the extension ranges")

    def new_gfx(self):
        return bytearray(b"\xff" * self.gfx_size)

    def load_gfx(self, path):
        g = bytearray(open(path, "rb").read())
        if len(g) != self.gfx_size:
            raise SystemExit(f"{path}: {len(g)} bytes, the {self.name} profile's region is {self.gfx_size} "
                             f"(CPS1_BOARD={self.name}; build the whole chain with one profile)")
        return g

    def capacity(self, layer):
        """Codes the layer's ranges hold (the home range's blank code included)."""
        return sum(b - a + 1 for a, b in self.ranges[layer])


class Sc1Tiles:
    """One builder's scroll1 tiles (8 rows of 8 pens, 15 transparent) -> codes.

    A scroll1 unit is 64 bytes: two 8 x 8 tiles side by side, bytes 0-3 and 4-7 of each 8-byte row.
    MAME shows the left tile in even tilemap columns and the right one in odd columns (cps1_v.cpp
    get_tile0_info); JTCPS1 shows the left tile, or the right one when the tile is x-flipped
    (jtcps1_tilemap.v). Capcom's own scroll1 units hold one tile in both halves (ffight units
    0x4400-0x4bff, megaman 0x0000-0x1802), which every rule reads the same. On a board with scroll1
    extension ranges (megaman) each tile gets a unit of its own, written in both halves, in the
    extension ranges from `first` (a code there), and a tile that a unit of those ranges below `first`
    already holds is reused. A one-bank board (ffightae) has no room for that: there a unit's halves
    hold an even-column and an odd-column tile, from `first` in the home range up to `last` (MAME's rule
    only)."""

    def __init__(self, board, gfx, first, last=None):
        self.board, self.gfx, self.first, self.last = board, gfx, first, last
        self.pairs = not board.sc1_ext()
        self.codes = {}
        if self.pairs:
            self.halves = ([], [])
            return
        self.base = board.sc1_ext_index(first)
        self.n = 0
        for i in range(self.base):
            code = board.sc1_ext_code(i)
            o = board.gfx_offset("sc1", code)
            d = bytes(gfx[o:o + 64])
            if d != b"\xff" * 64 and all(d[r * 8:r * 8 + 4] == d[r * 8 + 4:r * 8 + 8] for r in range(8)):
                self.codes.setdefault(d, code)

    def put(self, pix, col, tag=None):
        """pix: 8 rows of 8 pens for scroll1 column `col` -> code (tag: what else keeps two units
        apart on a one-bank board)"""
        from cps1_gfx import encode_8_pair
        if self.pairs:
            k = (pix, tag, col & 1)
            if k not in self.codes:
                h = self.halves[col & 1]
                if self.first + len(h) > self.last:
                    raise SystemExit("scroll1 region full")
                self.codes[k] = self.first + len(h)
                h.append(pix)
            return self.codes[k]
        d = bytes(encode_8_pair(pix, pix))
        if d not in self.codes:
            code = self.board.sc1_ext_code(self.base + self.n)
            self.n += 1
            self.board.put(self.gfx, "sc1", code, d)
            self.codes[d] = code
        return self.codes[d]

    def write(self):
        """the units of a one-bank board written; -> the next free code"""
        from cps1_gfx import encode_8_pair
        if not self.pairs:
            return self.board.sc1_ext_code(self.base + self.n, end=True)
        blank = tuple(tuple([15] * 8) for _ in range(8))
        units = max(len(self.halves[0]), len(self.halves[1]))
        for u in range(units):
            lt = self.halves[0][u] if u < len(self.halves[0]) else blank
            rt = self.halves[1][u] if u < len(self.halves[1]) else blank
            o = self.board.gfx_offset("sc1", self.first + u)
            self.gfx[o:o + 64] = encode_8_pair(lt, rt)
        return self.first + units

    def count(self):
        return self.n if not self.pairs else max(len(self.halves[0]), len(self.halves[1]))


PROFILES = {
    "ffightae": Board("ffightae", "S224B", 0x200000, {k: [HOME[k]] for k in LAYERS}),
    "megaman": Board("megaman", "RCM63B", 0x800000, {k: [HOME[k], EXT[k]] + ([EXT2[k]] if k in EXT2 else []) for k in LAYERS}),
}


def board(name=None):
    name = name or os.environ.get("CPS1_BOARD") or DEFAULT
    if name not in PROFILES:
        raise SystemExit(f"CPS1_BOARD={name}: no such profile ({', '.join(PROFILES)})")
    return PROFILES[name]


def _check():
    """The profiles' ranges against the mappers: no two layers share bytes, scroll1 in the first 4 MB."""
    for b in PROFILES.values():
        spans = []
        for k in LAYERS:
            for a, z in b.ranges[k]:
                lo, hi = b.gfx_offset(k, a), b.gfx_offset(k, z) + TILE_BYTES[k]
                spans.append((lo, hi, k))
                if k == "sc1":
                    assert hi <= 0x400000
        spans.sort()
        for (a0, a1, ka), (b0, b1, kb) in zip(spans, spans[1:]):
            assert a1 <= b0, (b.name, ka, kb)
        assert spans[-1][1] <= b.gfx_size


_check()
