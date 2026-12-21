"""Group D's screens (title, scores' and test menu's fonts, continue, the ending's pictures) as the SNES memory
images the converters read, built from ff2.sfc (ff2_image) and our recorded tables (tools/rombuild/recorded/d_*).

A screen ("dump" below) is what one frame of FF2 holds: VRAM, CGRAM, OAM and the PPU registers the converters
read. Everything comes from the ROM through ff2_image, placed where FF2's code puts it; the table says only
which loads a frame shows and the run-time numbers (registers, which map region a tilemap screen shows, which
palette set / id / fade / grey step a CGRAM row holds, the OAM entries, which ROM cel a piece of OBJ VRAM holds):

    screen  <name>  <area>  <kind>                  kind: a key of KINDS (ff2_image.SCREENS' jobs)
    reg     <name>  <field>  <value>                 a regs.tsv field (as Mesen's regs.tsv writes it)
    page    <name>  <vram word>  <region>  [<row0>  <rows>]
                                                     a 32 x 32 tilemap screen: the area map's page of that region
                                                     (ff2_image.page_table; -1: all 0), rows row0.. only (rest 0)
    text    <name>  <rom address>  <vram word>  <bytes>
                                                     a tilemap row DMA'd straight from the ROM ($80:8750's queue)
    cg      <name>  <cgram byte>  <source...>  [grey <k>]  [fade <f>]  [from <c>]
                                                     CGRAM from <cgram byte>: load <name> (ff2_image.cgram_loads or
                                                     CG_RAW, its whole span), set <n> (BG palettes 2-7), pid <id>
                                                     (32 bytes), setrow <n> <k> (row k of set n), e480 <k> (8 bytes
                                                     of $7F:E480 + 32 k at the BG3 palette's offset); toward grey
                                                     step k, then faded by f ($80:E80D, $80:8159); from <c>: only
                                                     colours c on (the rest as rows before left it: a palette
                                                     write the frame caught part way)
    oam     <name>  <index>  <x>  <y>  <tile>  <attr>  <large>
                                                     one OAM entry (x 9 bits); entries not listed are FF2's
                                                     parked entry (x 0, y 240 = $F0, tile 0, attr 0, small)
    obj     <name>  <vram word>  <rom address>  <bytes>
                                                     OBJ VRAM bytes from a raw ROM cel (the cel uploader $80:88E4)
    block   <name>  <vram word>  <map x>  <map y>  <columns>  <rows>
                                                     a block of the area map's cells from pixel (x, y) (through
                                                     page_table) into a tilemap from <vram word> ($80:A340's copy
                                                     to VRAM: the continue screen's picture, $83:D92E's record)
    bigtext <name>  <string>  <x>  <y>  <vram word>
                                                     $82:C9CC's 16 x 16 letters: the zero-ended string at <string>
                                                     (bank $82), X and Y as the caller sets them, into the message
                                                     rows $7E:233E, queued to <vram word>

Rows of a whole table (no screen):

    headimg <character>  <animation record's frame entry>  <frame entry whose image it shows>
                                                     cont_art.head_cels_rom: the head cels as the recordings gave
                                                     them (a record not listed shows its own image)
    tparam  <name>  <value>                          build_title_screen: a number of the recordings (offset: the
                                                     per-frame run's frames after the first; slide: the slide's
                                                     first frame)
    tstep   <frame>  <BG1 x>  <sprites screen>  <colours screen>
                                                     build_title_screen's script frame: FINAL FIGHT's x and the
                                                     screens its flame and colours come from ('-': none, the step
                                                     before repeats)

Fields are tab-separated; numbers decimal or 0x-hex; lines starting with # are comments.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ff2_image as fi  # noqa: E402
from ff2_unpack import lorom_off  # noqa: E402

KINDS = {
    "title": "title / attract (boot's licence job at $4800)",
    "ending": "ending scene",
    "ending_logo": "ending scene with the logo",
    "continue": "continue",
    "continue_over": "play",        # the continue screen's GAME OVER: $80:E8FF queues bg3_d000 over continue_4800
    "play": "play",
    "play1": "play, stage 1 (licence at $4800)",
    "card1": "stage card, stage 1 (licence at $4800)",
}
GLOBAL = ("headimg", "tparam", "tstep")
PARK = (0x100, 0xF0, 0, 0, 0)      # an unused OAM entry: x (-256), y, tile, attr, large
# CGRAM loads not in ff2_image.cgram_loads: name: (routine, CGRAM byte, ROM address, bytes)
CG_RAW = {
    "contfont": ("$80:E10B", 0x08, 0x83D9C1, 8),     # MVN $83:D9C1 -> $7E:2046: BG3 palette 1, the continue font's
}


def num(s):
    return int(s, 0)


def numeric(s):
    """a field as a number where it is one, else the text (a screen name)"""
    try:
        return int(s, 0)
    except ValueError:
        return s


class Table:
    """The rows of one or more d_* tables, by screen name."""

    def __init__(self, *paths):
        self.screens = {}
        self.order = []
        self.rows = {}                      # whole-table rows by kind
        for path in paths:
            for line in open(path):
                if not line.strip() or line.startswith("#"):
                    continue
                f = line.rstrip("\n").split("\t")
                if f[0] in GLOBAL:
                    self.rows.setdefault(f[0], []).append(tuple(numeric(v) for v in f[1:]))
                    continue
                kind, name = f[0], f[1]
                s = self.screens.get(name)
                if kind == "screen":
                    if s is not None:
                        raise SystemExit(f"{path}: screen {name} twice")
                    s = self.screens[name] = dict(area=num(f[2]) if f[2] != "-" else None, kind=f[3], regs={},
                                                  pages=[], text=[], cg=[], oam={}, obj=[], extra={})
                    self.order.append(name)
                    continue
                if s is None:
                    raise SystemExit(f"{path}: {kind} row before screen {name}")
                if kind == "reg":
                    s["regs"][f[2]] = f[3]
                elif kind == "page":
                    s["pages"].append(tuple(num(v) for v in f[2:]))
                elif kind == "text":
                    s["text"].append(tuple(num(v) for v in f[2:5]))
                elif kind == "cg":
                    s["cg"].append((num(f[2]), f[3:]))
                elif kind == "oam":
                    v = [num(x) for x in f[2:8]]
                    s["oam"][v[0]] = tuple(v[1:])
                elif kind == "obj":
                    s["obj"].append(tuple(num(v) for v in f[2:5]))
                elif kind in ("block", "bigtext"):
                    s.setdefault(kind, []).append(tuple(num(v) for v in f[2:]))
                else:
                    s["extra"].setdefault(kind, []).append(f[2:])
        self._cache = {}

    def __contains__(self, name):
        return name in self.screens

    def regs(self, name):
        return dict(self.screens[name]["regs"])

    def names(self, prefix):
        """the screens '<prefix>/...' in table order"""
        return [n for n in self.order if n.startswith(prefix + "/")]

    def dump(self, rom, name):
        """(vram, cgram, oam, regs) of the screen: 64 KB, 512 bytes, 544 bytes, {field: text}"""
        if name not in self._cache:
            if len(self._cache) > 64:
                self._cache.clear()
            self._cache[name] = build(rom, self.screens[name])
        return self._cache[name]


class Source:
    """A recording's stand-in for the converters: the screens '<run>/f<frame>' of a table (frame 6 digits)."""

    def __init__(self, rom, table, run):
        self.rom, self.table, self.run = rom, table, run

    def name(self, f):
        return "%s/f%06d" % (self.run, f)

    def has(self, f):
        return self.name(f) in self.table

    def dump(self, f):
        """(vram, cgram, oam, regs)"""
        return self.table.dump(self.rom, self.name(f))

    def regs(self, f):
        return self.table.dump(self.rom, self.name(f))[3]


def page_words(rom, area, region):
    """the 32 x 32-word tilemap page the area map holds for a 256 x 256 region (ff2_image.page_table)"""
    off = fi.page_table(rom, area)[region]
    m = fi.area_map(rom, area)
    page = bytes(m[off:off + 0x800])
    return page + bytes(0x800 - len(page))


def map_cell(rom, area, x, y):
    """the area map's tilemap word at pixel (x, y): its region's page (page_table), the cell in it"""
    off = fi.page_table(rom, area)[x // 256 + 32 * (y // 256)]
    if off == 0xFFFF:
        raise SystemExit(f"area {area}: no page at ({x}, {y})")
    m = fi.area_map(rom, area)
    o = off + 2 * (((y // 8) % 32) * 32 + (x // 8) % 32)
    return m[o] | m[o + 1] << 8


def big_letters(rom, string, x, y):
    """$82:C9CC: {byte offset in the message rows $7E:233E: word}; per character c of the zero-ended string
    (bank $82): w = ((Y >> 1) << 8 | $82:E937[c]) << 1 at X, w + 1 at X + 2, w + $10 and w + $11 a row
    ($40 bytes) below, X + 4; a space only X + 2"""
    out = {}
    hi = (y & 0xFF) >> 1
    o = lorom_off(0x820000 | string)
    while rom[o]:
        c = rom[o]
        if c != 0x20:
            w = ((hi << 8 | fi.raw(rom, 0x82E937 + c, 1)[0]) << 1) & 0xFFFF
            out[x] = w
            out[x + 2] = w + 1
            out[x + 0x40] = w + 0x10
            out[x + 0x42] = w + 0x11
            x += 2
        x += 2
        o += 1
    return out


def cg_source(rom, off, src):
    """the bytes a cg row writes at CGRAM byte off"""
    mods = {}
    while len(src) >= 2 and src[-2] in ("fade", "grey", "from"):
        mods[src[-2]] = num(src[-1])
        src = src[:-2]
    k = src[0]
    if k == "load":
        if src[1] in CG_RAW:
            r, lo, addr, n = CG_RAW[src[1]]
            data = fi.raw(rom, addr, n)
        else:
            r, lo, data = fi.cgram_loads(rom)[src[1]]
        if lo != off:
            raise SystemExit(f"cg load {src[1]} is at {lo:#x}, not {off:#x}")
    elif k == "set":
        data = fi.palette_set(rom, num(src[1]))
    elif k == "setrow":
        data = fi.palette_set(rom, num(src[1]))[32 * num(src[2]):32 * num(src[2]) + 32]
    elif k == "pid":
        data = fi.palette(rom, num(src[1]))
    elif k == "e480":
        data = fi.window_7f(rom, 0x7FE480 + 32 * num(src[1]) + off - 0x20, 8)
    else:
        raise SystemExit(f"unknown cg source {src}")
    if "grey" in mods:
        data = fi.toward_grey(bytes(data), mods["grey"])
    if "fade" in mods:
        data = fi.fade(bytes(data), mods["fade"])
    if "from" in mods:                       # only colours from this one on (a write caught part way)
        data = bytes(2 * mods["from"]) + bytes(data)[2 * mods["from"]:]
    return bytes(data)


def build(rom, s):
    vram = bytearray(0x10000)
    if s["kind"] != "-":
        img, _ = fi.vram_image(rom, fi.SCREENS[KINDS[s["kind"]]], s["area"])
        vram[:] = img
    for p in s["pages"]:
        word, region = p[0], p[1]
        data = bytearray(page_words(rom, s["area"], region) if region >= 0 else bytes(0x800))
        if len(p) > 2:
            r0, n = p[2], p[3]
            keep = data[64 * r0:64 * (r0 + n)]
            data = bytearray(0x800)
            data[64 * r0:64 * (r0 + n)] = keep
        vram[2 * word:2 * word + 0x800] = data
    for word, x, y, cols, rows in s.get("block", ()):
        for r in range(rows):
            for c in range(cols):
                w = map_cell(rom, s["area"], x + 8 * c, y + 8 * r)
                a = 2 * (word + 32 * r + c)
                vram[a:a + 2] = bytes((w & 0xFF, w >> 8))
    for string, x, y, word in s.get("bigtext", ()):
        for o, w in big_letters(rom, string, x, y).items():
            vram[2 * word + o:2 * word + o + 2] = bytes((w & 0xFF, w >> 8))
    for addr, word, size in s["text"]:
        vram[2 * word:2 * word + size] = fi.raw(rom, addr, size)
    for word, addr, size in s["obj"]:
        o = lorom_off(addr)
        vram[2 * word:2 * word + size] = rom[o:o + size]
    cg = bytearray(512)
    for off, src in s["cg"]:
        data = cg_source(rom, off, src)
        k = 2 * num(src[src.index("from") + 1]) if "from" in src else 0
        cg[off + k:off + len(data)] = data[k:]
    oam = bytearray(544)
    for i in range(128):
        x, y, t, a, large = s["oam"].get(i, PARK)
        oam[4 * i:4 * i + 4] = bytes((x & 0xFF, y, t & 0xFF, a))
        oam[512 + i // 4] |= (((x >> 8) & 1) | (large << 1)) << (2 * (i % 4))
    return bytes(vram), bytes(cg), bytes(oam), dict(s["regs"])


def card_font_vram(rom):
    """VRAM with the stage card's BG3 picture at BG3's characters ($4000, ff2_image.card_picture): its
    letters are the 8 x 16 stage-name font (letter c: characters c + $60 over c + $A0)"""
    v = bytearray(0x10000)
    v[0x8000:0x9000] = fi.card_picture(rom)
    return bytes(v)


def portrait_id(rom, chr_):
    """character chr_'s HUD portrait: the first byte of its name record ($82:EA3F + 2 chr_, $82:CBD3)"""
    w = fi.raw(rom, 0x82EA3F + 2 * chr_, 2)
    return fi.raw(rom, 0x820000 | w[0] | w[1] << 8, 1)[0]


def hud_portrait_vram(rom, chr_):
    """(VRAM, CGRAM) of a play screen's own HUD portrait for character chr_: portrait slot 0 (BG3 characters
    $10-$13, $82:CB2A) and the HUD palettes ($82:C2E4: BG3 palette 3 is the portraits')"""
    v = bytearray(0x10000)
    v[0x8100:0x8140] = fi.portrait(rom, portrait_id(rom, chr_))
    cg = bytearray(512)
    cg[0:64] = fi.hud_palettes(rom)
    return bytes(v), bytes(cg)


def recorded(name):
    """a d_* table's path in tools/rombuild/recorded"""
    return os.path.join(HERE, "recorded", name)
