"""The ROM image layer: the bytes FF2's own loads put in VRAM, CGRAM and work RAM, built from ff2.sfc.

Every array comes from a block unpacked by ff2_unpack (the routine at $80:A454) or from raw ROM, at the
addresses FF2's code uses (cited per function). Images are 64 KB (VRAM) or 512 bytes (CGRAM) with a mask
of the same size: mask 1 = the byte is what FF2's load writes there, mask 0 = not written by the loads
asked for (left 0). The converters call these functions instead of reading Mesen dumps.

VRAM addresses below are SNES word addresses unless named "byte"; image offsets are bytes (= 2 x word).

The DMA queue ($7E:246E index; per job $246F source, $2471 bank, $2472 size in bytes, $2474 VRAM word)
is drained by $80:8750. The jobs that carry ROM data (directly or through an unpacked block):

  name           routine (queueing)                     source                       size   VRAM word
  area           $80:A56F (from $80:DBA6 and others)    the area's packs at $7F:0000  end    $0000
  bg3_font       $80:A6E7 ($80:D5D7, $82:C498, $82:C5F4) $7F:C000                     $1000  $4000
  bg3_d000       $80:A649 ($80:E8FF, $82:95B8)           $7F:D000                     $0800  $4800
  bg3_d000_3900  $80:A6BC ($80:C287)                     $7F:D000                     $0800  $3900
  card           $82:C7C2                                $7F:E740                     $0800  $4000
  card_map       $82:C7C2 (second job)                   $7F:E500                     $0240  $4EE0
  card_lower     $82:C306 (job at $82:C323)              $7F:EF40                     $0800  $4400
  continue_4800  $80:E037                                $7F:EF40                     $0800  $4800
  logo           $80:B9CD, $80:CC23                      $7F:E000                     $0480  $3800
  licence        $80:D4DB                                $7F:F740                     $0200  $4800
  scene_font     $80:A674 ($80:AA37, $80:C27F, $80:D170) unpack($88:9800) at $7F:0000  $4000  $2000
  blk_b500       $80:A712 ($80:D287) + job $80:A740      unpack($88:B500) at $7F:0000  $0800  $4800

$7F:C000-$F952 is the boot block $87:F500 ($80:A551, called at $80:8A86); no load overwrites it, so each
$7F:Cxxx-$Fxxx source above is unpack($87:F500) + (address - $C000).

Not ROM loads (written at run time, not modelled here): the OBJ area (sprite cels from ROM by the cel
uploader $80:88E4 / $80:8942, per frame), the BG1 / BG2 tilemaps (columns from the $7F map, $80:87A3 /
$80:87C9), the BG3 tilemap (the HUD buffer $7E:223E and the message rows $7E:233E, $80:8750), the
portrait slots (VRAM $4080 + 32 slot, 64 bytes from $7F:D800 + 64 id, $82:CB2A).
"""
from functools import lru_cache

from ff2_unpack import lorom_off, unpack

BOOT_8000 = 0x88BB00          # $80:A533 -> $7F:8000
BOOT_C000 = 0x87F500          # $80:A551 -> $7F:C000
SCENE_FONT = 0x889800         # $80:A674 -> $7F:0000
BLK_B500 = 0x88B500           # $80:A712 -> $7F:0000
PAL_TABLE = 0x83F560          # sprite palettes, id L at + 32 L ($80:8102)
HUD_PALS = 0x83DC70           # $82:C2E4: 64 bytes -> CGRAM byte $00
BONUS_PAL = 0x83DCB0          # $82:C2F5: 8 bytes -> CGRAM byte $30 (BG3 palette 6, bonus stages)
PACK_PTRS = 0x88D900
GFX_LISTS = 0x8F91A4
MAP_PTRS = 0x8F93CF
CELL_PTRS = 0x9398D1
AREAS = 37

# name: (routine, source (CPU address; $7Fxxxx = work RAM window, else a packed block), size, VRAM word,
#        bytes of the size that come from the source (the rest is bank $7F as the load left it))
VRAM_JOBS = {
    "bg3_font": ("$80:A6E7", 0x7FC000, 0x1000, 0x4000, None),
    "bg3_d000": ("$80:A649", 0x7FD000, 0x0800, 0x4800, None),
    "bg3_d000_3900": ("$80:A6BC", 0x7FD000, 0x0800, 0x3900, None),
    "card": ("$82:C7C2", 0x7FE740, 0x0800, 0x4000, None),
    "card_map": ("$82:C7C2", 0x7FE500, 0x0240, 0x4EE0, None),
    "card_lower": ("$82:C306", 0x7FEF40, 0x0800, 0x4400, None),
    "continue_4800": ("$80:E037", 0x7FEF40, 0x0800, 0x4800, None),
    "logo": ("$80:B9CD", 0x7FE000, 0x0480, 0x3800, None),
    "licence": ("$80:D4DB", 0x7FF740, 0x0200, 0x4800, None),
    "scene_font": ("$80:A674", SCENE_FONT, 0x4000, 0x2000, "unpacked"),
    "blk_b500": ("$80:A712", BLK_B500, 0x0800, 0x4800, "unpacked"),
}

_cache = {}


def load_rom(path):
    rom = open(path, "rb").read()
    if len(rom) % 0x8000 == 0x200:
        rom = rom[0x200:]
    return rom


def _u(rom, src, **kw):
    key = (id(rom), src, kw.get("dst", 0), "bank" in kw)
    if key not in _cache:
        _cache[key] = unpack(rom, src, **kw)
    return _cache[key]


def p24(rom, a):
    o = lorom_off(a)
    return rom[o] | rom[o + 1] << 8 | rom[o + 2] << 16


def raw(rom, addr, size):
    """size bytes of the ROM at CPU address addr (LoROM)."""
    o = lorom_off(addr)
    return bytes(rom[o:o + size])


# ---- work RAM: bank $7F and the cells ------------------------------------------------------------

def boot_7f8000(rom):
    """unpack($88:BB00): $80:A533 (boot, $80:8A82) writes it at $7F:8000 (14,482 bytes, to $7F:B891)."""
    return _u(rom, BOOT_8000)


def boot_7fc000(rom):
    """unpack($87:F500): $80:A551 (boot, $80:8A86) writes it at $7F:C000 (14,674 bytes, to $7F:F951)."""
    return _u(rom, BOOT_C000)


def bank_7f_boot(rom):
    """Bank $7F after the boot unpacks: (64 KB image, mask). Both blocks in place, the rest unknown."""
    img, mask = bytearray(0x10000), bytearray(0x10000)
    for base, blk in ((0x8000, boot_7f8000(rom)), (0xC000, boot_7fc000(rom))):
        img[base:base + len(blk)] = blk
        mask[base:base + len(blk)] = b"\1" * len(blk)
    return img, mask


def window_7f(rom, addr, size):
    """size bytes of bank $7F at addr ($7F:8000-$B891 or $7F:C000-$F951): the boot blocks' bytes."""
    a = addr & 0xFFFF
    if 0x8000 <= a and a + size <= 0x8000 + len(boot_7f8000(rom)):
        return boot_7f8000(rom)[a - 0x8000:a - 0x8000 + size]
    if 0xC000 <= a and a + size <= 0xC000 + len(boot_7fc000(rom)):
        return boot_7fc000(rom)[a - 0xC000:a - 0xC000 + size]
    raise ValueError("$7F:%04X+%X is not inside a boot block" % (a, size))


def gfx_list(rom, area):
    """$80:A56F: the area's pack ids, list pointer $8F:91A4 + 3 area ($ADC6), up to $FF."""
    o = lorom_off(p24(rom, GFX_LISTS + 3 * area))
    ids = []
    while rom[o] != 0xFF:
        ids.append(rom[o])
        o += 1
    return ids


def pack_src(rom, k):
    """$80:A5AE: pack id k -> block pointer $88:D900 + 3 k."""
    return p24(rom, PACK_PTRS + 3 * k)


def gfx_pack(rom, k):
    """Graphics pack k unpacked (4bpp BG1 / BG2 characters; pack $00 = $88:DA83, 480 bytes, characters 1-15
    at VRAM word $0010 in every area that lists it)."""
    return _u(rom, pack_src(rom, k))


def map_src(rom, area):
    return p24(rom, MAP_PTRS + 3 * area)


def cell_src(rom, area):
    return p24(rom, CELL_PTRS + 3 * area)


def area_map(rom, area):
    """$80:A5F7 (from $80:9064): unpack($8F:93CF[area]) at $7F:0000, as loaded (FF2's $80:A340 block
    copies and $80:F211 wall breaks edit it later in the area)."""
    return _u(rom, map_src(rom, area))


def page_table(rom, area):
    """$80:9031 (before the map unpack): the 256-word table $7E:AB67, one word per 256 x 256-pixel region
    (32 to a row): the bank-$7F byte offset of a 32 x 32-word tilemap page (page k -> k x $800) or $FFFF.
    $80:9069 reads the area's list at $84:(word $84:C000 + 8 area): a width w, a row count r, then r rows
    of w page ids ($FF none); a list address of 0 leaves the table all $FFFF."""
    tbl = [0xFFFF] * 256
    ptr = raw(rom, 0x84C000 + 8 * area, 2)
    ptr = ptr[0] | ptr[1] << 8
    if ptr:
        o = lorom_off(0x840000 | ptr)
        w, rows = rom[o], rom[o + 1]
        y = 2
        for r in range(rows):
            for c in range(w):
                k = rom[o + y]
                y += 1
                tbl[32 * r + c] = 0xFFFF if k == 0xFF else (k << 11) & 0xFFFF
    return tbl


def area_cells(rom, area):
    """$80:A620 (from $80:E9D9): unpack($93:98D1[area]) at $7E:E000 (empty for areas 14 and 22)."""
    return _u(rom, cell_src(rom, area))


def area_gfx(rom, area):
    """$80:A56F: 32 zero bytes ($7F:0000-$001F cleared), then the packs in list order from $7F:0020;
    the queued DMA sends all of it ($06 = end) to VRAM word 0."""
    out = bytearray(32)
    for k in gfx_list(rom, area):
        out += gfx_pack(rom, k)
    return bytes(out)


# ---- the boot blocks' windows the converters read ------------------------------------------------

def palette_set(rom, n):
    """$80:8E32 (set n in A): 192 bytes from $7F:8000 + 192 n (MVN) into the CGRAM buffer $7E:207E, BG
    palettes 2-7 (CGRAM bytes $40-$FF). Level scripts pick n (e.g. $82:93D2 from $84:F211, $82:98CA from
    $84:BFFE)."""
    return window_7f(rom, 0x7F8000 + 192 * n, 192)


def cycle_state(rom, s):
    """The colour cycle's state s (0-2): 64 bytes at $7F:83C0 + $40 s; the first 32 go to BG palette 2,
    the next 32 to BG palette 6 ($81:F0A6)."""
    b = window_7f(rom, 0x7F83C0 + 0x40 * s, 64)
    return b[:32], b[32:]


def portrait(rom, pid):
    """Portrait id pid: 64 bytes (four 2bpp BG3 characters) at $7F:D800 + 64 pid; $82:CB2A queues it to
    VRAM $4080 + 32 slot (slots 0-3: BG3 characters $10-$1F)."""
    return window_7f(rom, 0x7FD800 + 64 * pid, 64)


def portraits(rom):
    """All 32 portraits ($7F:D800-$DFFF)."""
    return [portrait(rom, i) for i in range(32)]


def bg3_font(rom):
    """The play screens' BG3 characters (HUD font, panels, messages): $80:A6E7 queues $7F:C000, $1000
    bytes, to VRAM $4000 (BG3 character base $4000, 2bpp, characters 0-255)."""
    return window_7f(rom, 0x7FC000, 0x1000)


def card_picture(rom):
    """The stage card's BG3 picture: $82:C7C2 queues $7F:E740 ($800) to VRAM $4000 and $82:C306 queues
    $7F:EF40 ($800) to $4400: one $1000-byte run from $7F:E740."""
    return window_7f(rom, 0x7FE740, 0x1000)


# ---- VRAM ------------------------------------------------------------------------------------------

def scene_font_block(rom):
    """unpack($88:9800) as $80:A674 leaves it at $7F:0000: its last reference (distance $FFF) reads
    $7F:F801 of the boot block, so it is unpacked over bank $7F with the boot blocks placed (2,066 bytes)."""
    if ("sf", id(rom)) not in _cache:
        bank, _ = bank_7f_boot(rom)
        _cache[("sf", id(rom))] = unpack(rom, SCENE_FONT, bank=bytes(bank), dst=0)
    return _cache[("sf", id(rom))]


def vram_job(rom, name, area=None):
    """One VRAM load: (VRAM word, bytes, mask, routine). name is a VRAM_JOBS key or "area" (needs area).
    For scene_font / blk_b500 the DMA size exceeds the unpacked block: the tail is bank $7F as the load
    left it, masked 0."""
    if name == "area":
        g = area_gfx(rom, area)
        return 0, g, b"\1" * len(g), "$80:A56F"
    routine, src, size, word, kind = VRAM_JOBS[name]
    if kind is None:
        data = window_7f(rom, src, size)
        return word, data, b"\1" * size, routine
    blk = scene_font_block(rom) if src == SCENE_FONT else _u(rom, src)
    n = min(len(blk), size)
    return word, blk[:n] + bytes(size - n), b"\1" * n + bytes(size - n), routine


def vram_image(rom, jobs, area=None):
    """VRAM after the given loads in order: (64 KB image, 64 KB mask). jobs: names as in vram_job
    ("area" uses area). A later job overwrites earlier ones over its whole DMA; where its own bytes are not
    known (the tails of scene_font and blk_b500) the result is unknown (mask 0)."""
    img, mask = bytearray(0x10000), bytearray(0x10000)
    for name in jobs:
        word, data, m, _ = vram_job(rom, name, area)
        b = word * 2
        for i in range(len(data)):           # the whole DMA is written; bytes the job does not know become unknown
            img[(b + i) & 0xFFFF] = data[i] if m[i] else 0
            mask[(b + i) & 0xFFFF] = 1 if m[i] else 0
    return img, mask


# Screen kinds: the jobs whose last writes each kind of screen shows, in FF2's order (checked whole against
# every dump by check_image_layer.py). Most jobs first: a dump is the first kind it holds.
SCREENS = {
    "ending scene with the logo": ("area", "scene_font", "bg3_d000_3900", "logo", "bg3_font", "bg3_d000"),
    "ending scene": ("area", "scene_font", "bg3_d000_3900", "bg3_font", "bg3_d000"),
    "scene between stages": ("area", "scene_font", "bg3_font", "bg3_d000"),
    "scene between stages, next area not loaded": ("scene_font", "bg3_font", "bg3_d000"),
    "title / attract (boot's licence job at $4800)": ("area", "scene_font", "bg3_font", "licence"),
    "attract demo ($80:A712)": ("area", "bg3_font", "blk_b500"),
    "game over (logo job)": ("area", "bg3_font", "bg3_d000", "logo"),
    "stage card": ("area", "bg3_d000", "card", "card_lower"),
    "stage card, stage 1 (licence at $4800)": ("area", "licence", "card", "card_lower"),
    "stage clear": ("area", "bg3_font", "bg3_d000", "card"),
    "play": ("area", "bg3_font", "bg3_d000"),
    "play, stage 1 (licence at $4800)": ("area", "bg3_font", "licence"),
    "continue": ("area", "bg3_font", "continue_4800"),
    "licence screen, no area yet": ("bg3_font", "licence"),
}


def area_vram(rom, area, screen="play"):
    """An area's VRAM image for a kind of screen (SCREENS key, default "play"; stage 1's play is
    "play, stage 1 (licence at $4800)"): (64 KB image, mask). The card's map rows (card_map) lie in BG3's
    tilemap and are not included; add vram_job(rom, "card_map") where wanted."""
    return vram_image(rom, SCREENS[screen], area)


# ---- CGRAM -----------------------------------------------------------------------------------------

def palette(rom, pid):
    """Sprite palette id pid: 32 bytes at $83:F560 + 32 pid. $80:80E2 caches ids in the 8 OBJ palettes
    (CGRAM bytes $100 + 32 slot, by $80:8102; id $48 comes from $7E:25BD instead)."""
    return raw(rom, PAL_TABLE + 32 * pid, 32)


def hud_palettes(rom):
    """$82:C2E4: $83:DC70, 64 bytes, to CGRAM bytes $00-$3F (BG3's eight 4-colour palettes)."""
    return raw(rom, HUD_PALS, 64)


def bonus_palette(rom):
    """$82:C2F5 (from $82:C893 in a bonus stage): $83:DCB0, 8 bytes, to CGRAM bytes $30-$37."""
    return raw(rom, BONUS_PAL, 8)


def card_palettes(rom):
    """$82:C7B3: MVN 64 bytes from $7F:B540 to CGRAM bytes $00-$3F (the stage card's BG3 palettes)."""
    return window_7f(rom, 0x7FB540, 64)


def scene_palettes(rom, which):
    """$80:AD23 (which 0: $7F:B140) and $80:C780 (which 1: $7F:B440): 288 bytes to CGRAM bytes $C0-$1DF
    (palettes 6-14), each colour less the fade $201F."""
    return window_7f(rom, (0x7FB140, 0x7FB440)[which], 288)


# name: (routine, CGRAM byte offset, bytes as FF2 copies them before any fade)
def cgram_loads(rom):
    """FF2's fixed CGRAM loads into the buffer $7E:203E (DMA'd to CGRAM each frame by $80:86EF)."""
    return {
        "hud": ("$82:C2E4", 0x00, hud_palettes(rom)),
        "bonus": ("$82:C2F5", 0x30, bonus_palette(rom)),
        "card": ("$82:C7B3", 0x00, card_palettes(rom)),
        "title_text": ("$80:AA99", 0x20, raw(rom, 0x82E4EA, 32)),          # MVN $82:E4EA -> $7E:205E
        "bg3_e480": ("$80:BB0B", 0x20, window_7f(rom, 0x7FE480, 32)),      # $7F:E480,X (X = 0), faded
        "scene_b140": ("$80:AD23", 0xC0, scene_palettes(rom, 0)),
        "scene_b440": ("$80:C780", 0xC0, scene_palettes(rom, 1)),
    }


@lru_cache(maxsize=None)
def fade(colours, f):
    """FF2's fade (e.g. $80:8159, $80:8E4F, $80:AD23): each 5-bit channel less f, at least 0."""
    out = bytearray()
    for i in range(0, len(colours), 2):
        c = colours[i] | colours[i + 1] << 8
        r, g, b = max(0, (c & 31) - f), max(0, ((c >> 5) & 31) - f), max(0, ((c >> 10) & 31) - f)
        v = r | g << 5 | b << 10
        out += bytes((v & 255, v >> 8))
    return bytes(out)


def cgram_image(rom, loads=(), pset=None, sprites=None, cycle=None, fade_by=0):
    """CGRAM after the loads asked for, in order: (512-byte image, mask).
    loads: names from cgram_loads; pset: palette set n ($80:8E32, bytes $40-$FF); cycle: colour-cycle state
    s (palettes 2 and 6, $81:F0A6); sprites: {slot 0-7: palette id} ($80:8102, bytes $100 + 32 slot);
    fade_by: FF2's fade level $201F applied to everything."""
    img, mask = bytearray(512), bytearray(512)
    table = cgram_loads(rom)

    def put(off, data):
        img[off:off + len(data)] = fade(data, fade_by) if fade_by else data
        mask[off:off + len(data)] = b"\1" * len(data)
    for name in loads:
        _, off, data = table[name]
        put(off, data)
    if pset is not None:
        put(0x40, palette_set(rom, pset))
    if cycle is not None:
        p2, p6 = cycle_state(rom, cycle)
        put(0x40, p2)
        put(0xC0, p6)
    for slot, pid in (sprites or {}).items():
        put(0x100 + 32 * slot, palette(rom, pid))
    return img, mask


# single 32-byte palettes the level-script ops copy from the $7F:8000 block ($7F window, step between
# choices, CGRAM palette row): (routine, base, step, choices, row)
PALETTE_PICKS = [
    ("$80:AEEA", 0x7FADC0, 32, 4, 2),
    ("$81:F088", 0x7F88E0, 32, 256, 7),
    ("$81:F738", 0x7F9980, 1, 256, 4),     # and the next 32 bytes to row 7
    ("$81:F738", 0x7F99A0, 1, 256, 7),
    ("$81:F738", 0x7F9C80, 1, 256, 4),
    ("$81:F738", 0x7F9CA0, 1, 256, 7),
    ("$81:F7A4", 0x7F9660, 16, 16, 7),
]
BOOT_FILL = 0xFFFF            # $80:8ABD: the whole CGRAM buffer set to $FFFF at boot (CGRAM keeps 15 bits)


def picked_palettes(rom, row):
    """[(routine, k, 32 bytes)]: every palette PALETTE_PICKS can put in CGRAM palette row."""
    out = []
    for routine, base, step, n, r in PALETTE_PICKS:
        if r != row:
            continue
        for k in range(n):
            a = base + step * k
            if (a & 0xFFFF) + 32 <= 0x8000 + len(boot_7f8000(rom)):
                out.append((routine, k, window_7f(rom, a, 32)))
    return out


@lru_cache(maxsize=None)
def dim(colours):
    """$80:8DD5 (with $201F = 8): BG palettes 2-7 halved, (colour >> 1) & $3DEF."""
    out = bytearray()
    for i in range(0, len(colours), 2):
        v = ((colours[i] | colours[i + 1] << 8) >> 1) & 0x3DEF
        out += bytes((v & 255, v >> 8))
    return bytes(out)


@lru_cache(maxsize=None)
def grey(colours):
    """$80:E7A8 (the continue screen): palettes 2-15 saved to $7E:D8EF, each colour's grey
    (r + 2 g + b) / 4 into all three channels at $7E:DAAF."""
    out = bytearray()
    for i in range(0, len(colours), 2):
        c = colours[i] | colours[i + 1] << 8
        g = ((c & 31) + ((c & 0x3E0) >> 4) + ((colours[i + 1] & 0x7C) >> 2)) >> 2
        v = g | g << 5 | g << 10
        out += bytes((v & 255, v >> 8))
    return bytes(out)


@lru_cache(maxsize=None)
def toward_grey(colours, k):
    """$80:E80D step k (0-16): each channel of each colour moves k units from its value toward its
    grey ($80:E7A8), stopping there; written to the CGRAM buffer $7E:207E."""
    gy = grey(colours)
    out = bytearray()
    for i in range(0, len(colours), 2):
        c, g = colours[i] | colours[i + 1] << 8, gy[i] | gy[i + 1] << 8
        v = 0
        for sh in (0, 5, 10):
            o, t = (c >> sh) & 31, (g >> sh) & 31
            d = o - t
            d = max(0, d - k) if d >= 0 else min(0, d + k)
            v |= (t + d) << sh
        out += bytes((v & 255, v >> 8))
    return bytes(out)


def card_palette_states(rom):
    """$82:C78C: the card's BG3 palettes from $7F:(word $201F) + 128 k: 8 bytes to palette 0, 48 to
    palettes 2-7 (palette 1 is the blink's). The states lie in $7F:B500-$B88F."""
    return window_7f(rom, 0x7FB500, 0x390)


def bar_colours(rom):
    """The HUD bars' colours: $82:CB0E picks one of the 8 words at $82:E9E7 by $82:E9F7[value / 8];
    $82:CB93 writes it to colour 18 + 4 player, $82:CD0A to colour 26 + 4 panel (CGRAM buffer)."""
    b = raw(rom, 0x82E9E7, 16)
    return {b[i:i + 2] for i in range(0, 16, 2)}


def sprite_slots(wram):
    """{slot: palette id} from a work-RAM image: $80:80E2's cache, $7E:252B + 2 id = the entry X
    (negative = not cached), entry $24E9,X = 32 slot. A reading of FF2's state, for checks."""
    def w(a):
        return wram[a] | wram[a + 1] << 8
    out = {}
    for pid in range(0x49):
        x = w(0x252B + 2 * pid)
        if x < 0x8000:
            out[w(0x24E9 + x) // 32] = pid
    return out
