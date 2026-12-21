"""Decode SNES PPU memory dumps (Mesen2 captures) into images.

Inputs per capture frame: <frame>.vram (64 KiB), <frame>.cgram (512 B),
<frame>.oam (544 B), and a row of regs.tsv written by capture_stage1.lua.
Mesen2 reports tilemap and character base addresses in VRAM words.
"""
import csv
from PIL import Image


def load_regs(path):
    with open(path, newline="") as f:
        return {int(r["frame"]): r for r in csv.DictReader(f, delimiter="\t")}


def palette(cgram):
    """256 colours as (r, g, b) from BGR555 little-endian words."""
    out = []
    for i in range(256):
        w = cgram[2 * i] | (cgram[2 * i + 1] << 8)
        r, g, b = w & 31, (w >> 5) & 31, (w >> 10) & 31
        out.append(((r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2)))
    return out


def decode_tile(vram, byte_addr, bpp):
    """8x8 tile as rows of colour indices (0..2^bpp-1)."""
    rows = []
    for y in range(8):
        row = []
        for x in range(8):
            bit = 7 - x
            v = 0
            for plane in range(bpp):
                base = byte_addr + (plane // 2) * 16 + y * 2 + (plane & 1)
                v |= ((vram[base & 0xFFFF] >> bit) & 1) << plane
            row.append(v)
        rows.append(row)
    return rows


def render_bg(vram, cgram, map_word, chr_word, bpp, double_w, double_h, pal_base=0):
    """Render a whole BG tilemap (32 or 64 tiles each way) as RGBA, colour 0
    transparent. Returns (image, priority_mask image 'L')."""
    pal = palette(cgram)
    tw, th = (64 if double_w else 32), (64 if double_h else 32)
    img = Image.new("RGBA", (tw * 8, th * 8), (0, 0, 0, 0))
    pri = Image.new("L", (tw * 8, th * 8), 0)
    px, pp = img.load(), pri.load()
    tile_bytes = 8 * bpp
    for ty in range(th):
        for tx in range(tw):
            # 32x32 screens laid out SC0 SC1 / SC2 SC3
            screen = (tx // 32) + (ty // 32) * (2 if double_w else 1)
            word = map_word + screen * 0x400 + (ty % 32) * 32 + (tx % 32)
            a = (word * 2) & 0xFFFF
            e = vram[a] | (vram[a + 1] << 8)
            tile, pn = e & 0x3FF, (e >> 10) & 7
            prio, hf, vf = (e >> 13) & 1, (e >> 14) & 1, (e >> 15) & 1
            rows = decode_tile(vram, chr_word * 2 + tile * tile_bytes, bpp)
            cbase = pal_base + pn * (1 << bpp)
            for y in range(8):
                for x in range(8):
                    c = rows[7 - y if vf else y][7 - x if hf else x]
                    if c:
                        X, Y = tx * 8 + x, ty * 8 + y
                        px[X, Y] = pal[cbase + c] + (255,)
                        pp[X, Y] = 255 if prio else 128
    return img, pri


def window(full, hs, vs, w=256, h=224):
    """The visible w x h window of a wrapped tilemap image at scroll (hs, vs)."""
    W, H = full.size
    out = Image.new(full.mode, (w, h))
    for y in range(h):
        sy = (vs + 1 + y) % H  # SNES shows line vscroll+1 on screen line 0
        row = full.crop((0, sy, W, sy + 1))
        sx = hs % W
        if sx + w <= W:
            out.paste(row.crop((sx, 0, sx + w, 1)), (0, y))
        else:
            first = W - sx
            out.paste(row.crop((sx, 0, W, 1)), (0, y))
            out.paste(row.crop((0, 0, w - first, 1)), (first, y))
    return out


def layer_params(regs_row, layer):
    k = f"bg{layer}_"
    return dict(
        hs=int(regs_row[k + "hs"]), vs=int(regs_row[k + "vs"]),
        map_word=int(regs_row[k + "map"]), chr_word=int(regs_row[k + "chr"]),
        double_w=regs_row[k + "dw"] == "true", double_h=regs_row[k + "dh"] == "true",
    )


# OBSEL size modes: (small w, small h, large w, large h)
OBJ_SIZES = {0: (8, 8, 16, 16), 1: (8, 8, 32, 32), 2: (8, 8, 64, 64), 3: (16, 16, 32, 32),
             4: (16, 16, 64, 64), 5: (32, 32, 64, 64), 6: (16, 32, 32, 64), 7: (16, 32, 32, 32)}


def oam_entries(oam, size_mode):
    """All 128 OAM entries as dicts (x is signed, -256..255)."""
    sizes = OBJ_SIZES[size_mode]
    out = []
    for i in range(128):
        b = oam[i * 4:i * 4 + 4]
        hi = (oam[512 + i // 4] >> ((i % 4) * 2)) & 3
        x = b[0] | ((hi & 1) << 8)
        if x >= 256:
            x -= 512
        large = (hi >> 1) & 1
        w, h = (sizes[2], sizes[3]) if large else (sizes[0], sizes[1])
        a = b[3]
        out.append(dict(i=i, x=x, y=b[1], tile=b[2] | ((a & 1) << 8), pal=(a >> 1) & 7,
                        prio=(a >> 4) & 3, hf=(a >> 6) & 1, vf=(a >> 7) & 1, w=w, h=h))
    return out


def draw_sprite(img, e, vram, cgram, base_word, offset_word):
    """Draw one OAM entry into an RGBA image at its screen position."""
    pal = palette(cgram)
    px = img.load()
    W, H = img.size
    for ty in range(e["h"] // 8):
        for tx in range(e["w"] // 8):
            t = e["tile"]
            lo = ((t & 0x0F) + tx) & 0x0F
            hi = ((t >> 4) + ty) & 0x0F
            n = (t & 0x100) | (hi << 4) | lo
            word = base_word + (n & 0xFF) * 16 + (offset_word if n & 0x100 else 0)
            rows = decode_tile(vram, word * 2, 4)
            dx = (e["w"] // 8 - 1 - tx) if e["hf"] else tx
            dy = (e["h"] // 8 - 1 - ty) if e["vf"] else ty
            for y in range(8):
                for x in range(8):
                    c = rows[7 - y if e["vf"] else y][7 - x if e["hf"] else x]
                    if c:
                        X, Y = e["x"] + dx * 8 + x, (e["y"] + dy * 8 + y) & 0xFF
                        if 0 <= X < W and 0 <= Y < H:
                            px[X, Y] = pal[128 + e["pal"] * 16 + c] + (255,)
