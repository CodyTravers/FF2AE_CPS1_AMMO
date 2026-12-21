"""Render FF2 sprite frames straight from the ROM (no emulator snapshot).

Formats (docs/re/ff2_engine_notes.md):
  animation record : 4 bytes  frame entry (16-bit, bank $83), duration (0 = jump), flags
  frame entry      : 8 bytes  ..., [3]/[4] x/y offset (signed), [5..7] piece list pointer
  piece list       : count, then 4-byte pieces: word (bit 15 = 32x32, else 16x16;
                     low 12 bits = tile id), x offset, y offset ($F0-$FF = -16..-1)
  tile data        : 32x32 blocks of 4x4 8x8 tiles in row order (512 bytes) from the
                     graphics base; a 32x32 piece's id is its block x 4, a 16x16 piece is
                     quadrant (id & 3) of block id >> 2 (see tile8_offset)
The graphics base comes from the run-time table at $7E:A722 (3 bytes per set), indexed
by the object's graphics set (+$2C).
"""
from PIL import Image


class Rom:
    def __init__(self, path):
        self.b = open(path, "rb").read()

    @staticmethod
    def off(a):
        return ((a >> 16) & 0x7F) * 0x8000 + (a & 0xFFFF) - 0x8000

    def r8(self, a):
        return self.b[self.off(a)]

    def r16(self, a):
        return self.r8(a) | (self.r8(a + 1) << 8)


def s8(v):
    return v - 256 if v >= 128 else v


def piece_offset(v):
    """FF2's piece offsets: (v + 16) & 255 - 16."""
    return ((v + 16) & 0xFF) - 16


def tile_pixels(rom, file_off):
    rows = []
    for y in range(8):
        row = []
        for x in range(8):
            v = 0
            for plane in range(4):
                b = rom.b[file_off + (plane // 2) * 16 + y * 2 + (plane & 1)]
                v |= ((b >> (7 - x)) & 1) << plane
            row.append(v)
        rows.append(row)
    return rows


def tile8_offset(tid, size, tx, ty):
    """Byte offset from the graphics base of 8x8 tile (tx, ty) of a piece."""
    unit = (tid >> 2) * 16 + ((tid & 3) >> 1) * 8 + (tid & 1) * 2 + ty * 4 + tx
    return unit * 32


def frame_pieces(rom, entry):
    """Pieces of a frame entry: list of (x, y, size, tile id, word) relative to the feet."""
    dx, dy = s8(rom.r8(entry + 3)), s8(rom.r8(entry + 4))
    plist = rom.r16(entry + 5) | (rom.r8(entry + 7) << 16)
    out = []
    for i in range(rom.r8(plist)):
        p = plist + 1 + i * 4
        word = rom.r16(p)
        out.append((dx + piece_offset(rom.r8(p + 2)), dy + piece_offset(rom.r8(p + 3)),
                    32 if word & 0x8000 else 16, word & 0xFFF, word))
    return out


def render_frame(rom, entry, base_off, colours, flip=False):
    """RGBA image of one frame and the feet position inside it."""
    pieces = frame_pieces(rom, entry)
    if not pieces:
        return None, (0, 0)
    x0 = min(p[0] for p in pieces); y0 = min(p[1] for p in pieces)
    x1 = max(p[0] + p[2] for p in pieces); y1 = max(p[1] + p[2] for p in pieces)
    img = Image.new("RGBA", (x1 - x0, y1 - y0), (0, 0, 0, 0))
    px = img.load()
    for x, y, size, tid, word in pieces:
        per_row = size // 8
        for ty in range(per_row):
            for tx in range(per_row):
                rows = tile_pixels(rom, base_off + tile8_offset(tid, size, tx, ty))
                for yy in range(8):
                    for xx in range(8):
                        c = rows[yy][xx]
                        if c:
                            px[x - x0 + tx * 8 + xx, y - y0 + ty * 8 + yy] = colours[c] + (255,)
    if flip:
        img = img.transpose(Image.FLIP_LEFT_RIGHT)
        return img, (x1, -y0)
    return img, (-x0, -y0)
