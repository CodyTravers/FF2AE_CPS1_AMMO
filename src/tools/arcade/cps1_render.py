"""Draw CPS-1 tiles from the asset builders' gfx.bin into PIL images, for the
host-side pictures of the arcade screens (hud3_demo, select_render).
Layouts as tools/convert/cps1_gfx.py encodes them; pen 15 is transparent."""
from PIL import Image


def _unpack8(b4):
    return [sum(((b4[p] >> (7 - x)) & 1) << p for p in range(4)) for x in range(8)]


def sc1_tile(gfx, code, odd):
    """the 8 x 8 pens a scroll1 code shows at an even (odd = 0) or odd column"""
    u = gfx[code * 64:code * 64 + 64]
    return [_unpack8(u[y * 8 + 4 * odd:y * 8 + 4 * odd + 4]) for y in range(8)]


def tile16(gfx, code):
    """the 16 x 16 pens of a sprite or scroll2 code"""
    u = gfx[code * 128:code * 128 + 128]
    return [_unpack8(u[y * 8:y * 8 + 4]) + _unpack8(u[y * 8 + 4:y * 8 + 8]) for y in range(16)]


def rgb(word):
    """a CPS-1 palette word (brightness, R, G, B nibbles) at full brightness"""
    return tuple(((word >> s) & 15) * 17 for s in (8, 4, 0))


def put(img, x0, y0, pens, pal16, flip_x=False):
    px = img.load()
    W, H = img.size
    for y, row in enumerate(pens):
        for x, p in enumerate(row[::-1] if flip_x else row):
            X, Y = x0 + x, y0 + y
            if p != 15 and 0 <= X < W and 0 <= Y < H:
                px[X, Y] = rgb(pal16[p]) + (255,) if img.mode == "RGBA" else rgb(pal16[p])


def c_words(path, name):
    """the numbers of a generated C array (by name) in an asset .c file"""
    import re
    s = open(path).read()
    m = re.search(name + r"\[[^\]]*\](?:\[[^\]]*\])? = \{(.*?)\};", s, re.S)
    return [int(x, 0) for x in re.findall(r"0x[0-9a-fA-F]+|\b\d+\b", m.group(1))]


def blank(w=384, h=224):
    return Image.new("RGB", (w, h), (0, 0, 0))
