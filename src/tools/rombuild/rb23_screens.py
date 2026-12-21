"""The select screen and the story intro as the SNES memory images their converters read, built from ff2.sfc
(ff2_image, d_screens) and our recorded tables (tools/rombuild/recorded/rb23_select.tsv, rb23_intro.tsv).

The select screen (build_select --rom) is one d_screens screen (format in d_screens' docstring): area 24's
loads, its map's pages 0 and 1 as the BG1 / BG2 tilemaps, the CGRAM loads, the cursor frames' OAM entries and
their ROM cels. render_layers draws its background layers (no sprites) as the screenshots showed them.

The intro (build_intro --table) is a timeline of changes, applied in frame order to a VRAM / CGRAM / OAM image
and to the PPU registers. IntroSource serves them to build_intro in place of its Capture (the same interface:
regs[f], state(f), window1(f)). Rows (tab-separated; numbers decimal or 0x-hex; # comments):

    last    <frame>                            the timeline's last frame (registers to it, memory to its dump)
    reg     <frame>  <field>  <value>          a regs.tsv field from this frame on (as the recordings write it)
    win     <frame>  <left>  <right>           window 1's left / right edge at line 112 from this frame on
                                               (the circle of scene E); '-' '-': window 1 not set by HDMA
    job     <dump>  <name>  [<area>]           a VRAM load (ff2_image.vram_job; area: the area's graphics)
    page    <dump>  <vram word>  <area>  <region>
                                               a 32 x 32 tilemap screen: the area map's page of that region
                                               (d_screens.page_words; region -1: all 0)
    block   <dump>  <vram word>  <area>  <map x>  <map y>  <columns>  <rows>
                                               the area map's cells from pixel (x, y) into the tilemap from
                                               <vram word> ($80:A340's copy: the fire's frames, the mouths)
    rom     <dump>  <vram word>  <rom address>  <bytes>
                                               tilemap words straight from the ROM ($80:8750's queue: the
                                               CAPCOM logo's rows)
    fill    <dump>  <vram word>  <words>  <value>
                                               <words> tilemap words of one value (the text pages' clears)
    chars   <dump>  <vram word>  <rom address>  <count>  <attr>  <half>
                                               text cells: each character byte c from the ROM address on is
                                               the word attr | (c - $20) (half top) or attr | (c + $20)
                                               (half bottom), or both, the bottom 32 words on (half pair):
                                               FF2's 8 x 16 intro font, letter c in characters c - $20 over
                                               c + $20 ($80:D066, $80:B2A2)
    obj     <dump>  <vram word>  <rom address>  <bytes>
                                               OBJ VRAM bytes from a raw ROM cel (the cel uploader $80:88E4)
    oam     <dump>  <index>  <x>  <y>  <tile>  <attr>  <large>
                                               one OAM entry (x 9 bits)
    oamoff  <dump>                             every OAM entry parked (x 0, y 240, tile 0, attr 0, small)
    cg      <dump>  <cgram byte>  <source...>  [fade <f>]  [from <c>]  [upto <c>]
                                               CGRAM from <cgram byte>: the d_screens sources (load <name>,
                                               set <n>, setrow <n> <k>, pid <id>), w7f <address> <bytes> (a
                                               window of the boot blocks: $7F:E480 + 32 k, the CAPCOM logo's
                                               steps, $80:BB0B), blend <n> <m> <level> (the row of $80:8EC3's
                                               mix, rows 2-7),
                                               fill <word> <bytes>; faded by f ($80:8159); from <c> / upto <c>:
                                               only colours c on / before c (a palette write the frame caught
                                               part way)

<dump> is the frame whose end-of-frame memory the row changes: build_intro draws frame f with dump f - 1
(its Capture.state). Rows of one frame apply in table order. The tables hold numbers only: registers, frame
numbers, area / region / set / palette numbers, fade and blend steps, map pixel coordinates, OAM fields and
ROM addresses; no pixels and no ROM bytes.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ff2_image as fi  # noqa: E402
import d_screens as ds  # noqa: E402
from ff2_unpack import lorom_off  # noqa: E402

BOOT_FILL = 0x7FFF               # CGRAM after $80:8ABD's $FFFF fill (CGRAM keeps 15 bits)
CIRCLE_LINE = 112                # the line build_intro reads the circle's radius at


def recorded(name):
    return os.path.join(HERE, "recorded", name)


# ---- the select screen -------------------------------------------------------------------------------

def render_layers(vram, cgram, regs, layers=(1, 2, 3), w=256, h=224):
    """the screen's BG layers in mode 1 (BG1, BG2 4 bpp, BG3 2 bpp; tile priority bits; BG3's high tiles
    below the 4 bpp layers, as with $2105 bit 3 clear) over the backdrop (colour 0), as an RGB image; regs:
    the Mesen fields bg0_* - bg2_* (BG1 - BG3) as the select recording names them"""
    from PIL import Image
    from snes_ppu import decode_tile, palette
    pal = palette(cgram)
    rank = {1: (8, 5), 2: (7, 4), 3: (2, 0)}      # (high, low) priority ranks, front = larger
    best = [[(-1, 0)] * w for _ in range(h)]
    tiles = {}
    for n in layers:
        k = f"bg{n - 1}_"
        bpp = 2 if n == 3 else 4
        hs, vs = int(regs[k + "hs"]), int(regs[k + "vs"])
        mw, cw = int(regs[k + "map"]), int(regs[k + "chr"])
        dw, dh = regs[k + "dw"] == "true", regs[k + "dh"] == "true"
        W, H = (512 if dw else 256), (512 if dh else 256)
        for y in range(h):
            ty = (vs + 1 + y) % H
            row = best[y]
            for x in range(w):
                tx = (hs + x) % W
                scr = tx // 256 + (ty // 256) * (2 if dw else 1)
                a = ((mw + scr * 0x400 + ((ty % 256) // 8) * 32 + (tx % 256) // 8) * 2) & 0xFFFF
                e = vram[a] | vram[a + 1] << 8
                ta = (cw * 2 + (e & 0x3FF) * 8 * bpp) & 0xFFFF
                t = tiles.get((ta, bpp))
                if t is None:
                    t = tiles[(ta, bpp)] = decode_tile(vram, ta, bpp)
                yy, xx = ty % 8, tx % 8
                c = t[7 - yy if e >> 15 & 1 else yy][7 - xx if e >> 14 & 1 else xx]
                if c:
                    r = rank[n][0 if e >> 13 & 1 else 1]
                    if r > row[x][0]:
                        row[x] = (r, ((e >> 10) & 7) * (1 << bpp) + c)
    img = Image.new("RGB", (w, h))
    px = img.load()
    for y in range(h):
        for x in range(w):
            px[x, y] = pal[max(0, best[y][x][1])]
    return img


# ---- the intro ---------------------------------------------------------------------------------------

def blend(rom, n, m, level):
    """$80:8EC3 with $201F = level: palette sets n and m ($7F:8000 + 192 set) mixed channel by channel in place
    ((a & mask) * level >> 8) + ((b & mask) * (256 - level) >> 8), masked; 96 colours for CGRAM rows 2-7"""
    a, b = fi.palette_set(rom, n), fi.palette_set(rom, m)
    out = bytearray()
    for i in range(0, 192, 2):
        x, y = a[i] | a[i + 1] << 8, b[i] | b[i + 1] << 8
        v = 0
        for mask in (0x1F, 0x3E0, 0x7C00):
            v |= ((((x & mask) * level) >> 8) + (((y & mask) * (256 - level)) >> 8)) & mask
        out += bytes((v & 255, v >> 8))
    return bytes(out)


def cg_bytes(rom, off, src):
    """(bytes from CGRAM byte off, first colour written, colours written) of a cg row's source"""
    src = list(src)
    mods = {}
    while len(src) >= 2 and src[-2] in ("fade", "from", "upto"):
        mods[src[-2]] = ds.num(src[-1])
        src = src[:-2]
    k = src[0]
    if k == "blend":
        data = blend(rom, ds.num(src[1]), ds.num(src[2]), ds.num(src[3]))[off - 0x40:off - 0x40 + 32]
    elif k == "w7f":
        data = fi.window_7f(rom, ds.num(src[1]), ds.num(src[2]))
    elif k == "fill":
        v = ds.num(src[1])
        data = bytes((v & 255, v >> 8)) * (ds.num(src[2]) // 2)
    else:
        data = ds.cg_source(rom, off, src)
    if "fade" in mods:
        data = fi.fade(bytes(data), mods["fade"])
    lo, hi = mods.get("from", 0), mods.get("upto", len(data) // 2)
    return bytes(data), lo, hi


class IntroTable:
    """rb23_intro.tsv: the register timeline, the window timeline and the memory changes per dump frame"""

    def __init__(self, path):
        self.regs, self.win, self.ops = [], [], {}
        self.last = None
        for line in open(path):
            if not line.strip() or line.startswith("#"):
                continue
            f = line.rstrip("\n").split("\t")
            k, t = f[0], int(f[1])
            if k == "last":
                self.last = t
            elif k == "reg":
                self.regs.append((t, f[2], f[3]))
            elif k == "win":
                self.win.append((t, None if f[2] == "-" else (int(f[2]), int(f[3]))))
            else:
                self.ops.setdefault(t, []).append((k, f[2:]))


class IntroSource:
    """build_intro's Capture from the ROM and rb23_intro.tsv: regs[f] (a dict of regs.tsv fields as text),
    state(f) (the VRAM, CGRAM and OAM frame f is drawn with: dump f - 1), window1(f)"""

    def __init__(self, rom, path):
        self.rom = rom
        t = IntroTable(path)
        self.lines = []
        frames = sorted({f for f, _, _ in t.regs})
        self.regs = {}
        cur, i = {}, 0
        rows = sorted(t.regs, key=lambda r: r[0])
        for f in range(frames[0], max(frames[-1], t.last or 0) + 1):
            while i < len(rows) and rows[i][0] <= f:
                cur[rows[i][1]] = rows[i][2]
                i += 1
            cur["frame"] = str(f)
            self.regs[f] = dict(cur)
        self._win = sorted(t.win, key=lambda r: r[0])
        self._dumps = self._replay(t.ops, (t.last or 0) - 1)

    def _replay(self, ops, last):
        vram, cg, oam = bytearray(0x10000), bytearray(512), bytearray(544)
        park(oam)
        out = {}
        cur = None
        for d in range(min(ops), max(max(ops), last) + 1):
            if d in ops:
                apply_rows(self.rom, ops[d], vram, cg, oam)
            if d in ops or cur is None:
                cur = (bytes(vram), bytes(cg), bytes(oam))
            out[d] = cur
        return out

    def dump(self, f):
        if f not in self._dumps:
            raise SystemExit(f"rb23_intro: no state for dump {f}")
        return self._dumps[f]

    def state(self, f):
        """what frame f is drawn with"""
        return self.dump(f - 1)

    def window1(self, f):
        """window 1's (left, right) at each line of frame f (only line CIRCLE_LINE is recorded: build_intro
        reads the circle's radius there); None where the window is not set"""
        w = None
        for t, v in self._win:
            if t > f:
                break
            w = v
        return None if w is None else [w] * 224


def apply_rows(rom, rows, vram, cg, oam):
    """one dump's rows [(kind, [fields])] applied in order to the arrays (bytearrays, changed in place)"""
    for k, a in rows:
        if k == "job":
            word, data, mask, _ = fi.vram_job(rom, a[0], int(a[1]) if len(a) > 1 else None)
            for j in range(len(data)):
                vram[(2 * word + j) & 0xFFFF] = data[j] if mask[j] else 0
        elif k == "page":
            word, area, region = ds.num(a[0]), int(a[1]), int(a[2])
            vram[2 * word:2 * word + 0x800] = ds.page_words(rom, area, region) if region >= 0 else bytes(0x800)
        elif k == "block":
            word, area, x, y, cols, nrows = (ds.num(v) for v in a)
            for r in range(nrows):
                for c in range(cols):
                    w = ds.map_cell(rom, area, x + 8 * c, y + 8 * r)
                    o = 2 * (word + 32 * r + c)
                    vram[o:o + 2] = bytes((w & 255, w >> 8))
        elif k == "rom":
            word, addr, n = (ds.num(v) for v in a)
            vram[2 * word:2 * word + n] = fi.raw(rom, addr, n)
        elif k == "fill":
            word, n, v = (ds.num(x) for x in a)
            vram[2 * word:2 * word + 2 * n] = bytes((v & 255, v >> 8)) * n
        elif k == "chars":
            word, addr, n, attr = (ds.num(v) for v in a[:4])
            halves = {"top": ((0, -0x20),), "bottom": ((0, 0x20),), "pair": ((0, -0x20), (32, 0x20))}[a[4]]
            for j, c in enumerate(fi.raw(rom, addr, n)):
                for dw, d20 in halves:
                    w = attr | ((c + d20) & 0x3FF)
                    o = 2 * (word + dw + j)
                    vram[o:o + 2] = bytes((w & 255, w >> 8))
        elif k == "obj":
            word, addr, n = (ds.num(v) for v in a)
            o = lorom_off(addr)
            vram[2 * word:2 * word + n] = rom[o:o + n]
        elif k == "oam":
            i, x, y, tile, attr, large = (ds.num(v) for v in a)
            put_oam(oam, i, x, y, tile, attr, large)
        elif k == "oamoff":
            park(oam)
        elif k == "cg":
            off = ds.num(a[0])
            data, lo, hi = cg_bytes(rom, off, a[1:])
            cg[off + 2 * lo:off + 2 * hi] = data[2 * lo:2 * hi]
        else:
            raise SystemExit(f"rb23_intro: unknown row {k}")


def park(oam):
    for i in range(128):
        put_oam(oam, i, *ds.PARK)


def put_oam(oam, i, x, y, tile, attr, large):
    oam[4 * i:4 * i + 4] = bytes((x & 0xFF, y, tile & 0xFF, attr))
    sh = 2 * (i % 4)
    oam[512 + i // 4] = (oam[512 + i // 4] & ~(3 << sh)) | ((((x >> 8) & 1) | (large << 1)) << sh)
