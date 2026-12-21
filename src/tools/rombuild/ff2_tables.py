"""FF2's block tables, read from the ROM (addresses from the 65816 callers of $80:A454).

$80:A56F  graphics: list pointer $8F:91A4 + 3 * area ($ADC6); the list holds pack ids up to $FF;
          pack id k -> block pointer $88:D900 + 3 * k. The packs are unpacked one after another
          from $7F:0020 ($7F:0000-$001F zeroed first) and queued as one DMA $7F:0000 -> VRAM 0.
$80:A5F7  map: pointer $8F:93CF + 3 * area -> $7F:0000.
$80:A620  collision cells: pointer $93:98D1 + 3 * area -> $7E:E000.
$80:A533  (boot, $80:8A82) $88:BB00 -> $7F:8000.
$80:A551  (boot, $80:8A86) $87:F500 -> $7F:C000.
$80:A674  $88:9800 -> $7F:0000 (2066 bytes), then DMA $7F:0000 size $4000 -> VRAM word $2000 (callers $80:AA37,
          $80:C27F, $80:D170).
$80:A712  $88:B500 -> $7F:0000 (caller $80:D288).
"""
from ff2_unpack import lorom_off, unpack

AREAS = 37
GFX_LISTS = 0x8F91A4
MAP_PTRS = 0x8F93CF
CELL_PTRS = 0x9398D1
PACK_PTRS = 0x88D900
FIXED = [  # (name, source, destination, caller)
    ("boot_7f8000", 0x88BB00, 0x7F8000, "$80:A533"),
    ("boot_7fc000", 0x87F500, 0x7FC000, "$80:A551"),
    ("font_889800", 0x889800, 0x7F0000, "$80:A674"),
    ("blk_88b500", 0x88B500, 0x7F0000, "$80:A712"),
]


def p24(rom, a):
    o = lorom_off(a)
    return rom[o] | rom[o + 1] << 8 | rom[o + 2] << 16


def gfx_list(rom, area):
    o = lorom_off(p24(rom, GFX_LISTS + 3 * area))
    ids = []
    while rom[o] != 0xFF:
        ids.append(rom[o])
        o += 1
    return ids


def pack_src(rom, k):
    return p24(rom, PACK_PTRS + 3 * k)


def map_src(rom, area):
    return p24(rom, MAP_PTRS + 3 * area)


def cell_src(rom, area):
    return p24(rom, CELL_PTRS + 3 * area)


def area_vram_image(rom, area):
    """Bytes FF2 DMAs to VRAM 0 for an area: 32 zero bytes, then the packs in list order."""
    out = bytearray(32)
    for k in gfx_list(rom, area):
        out += unpack(rom, pack_src(rom, k))
    return bytes(out)


def load_rom(path):
    rom = open(path, "rb").read()
    if len(rom) % 0x8000 == 0x200:
        rom = rom[0x200:]
    return rom


# The ROM image layer (step 2.1.0): VRAM / CGRAM / work-RAM arrays from FF2's loads, see ff2_image.py.
from ff2_image import (  # noqa: E402,F401
    BOOT_FILL, PALETTE_PICKS, SCREENS, VRAM_JOBS, area_cells, area_gfx, area_map, area_vram, bank_7f_boot, bar_colours,
    bg3_font, bonus_palette, boot_7f8000, boot_7fc000, card_palette_states, card_palettes, card_picture,
    cgram_image, cgram_loads, cycle_state, dim, fade, gfx_pack, grey, hud_palettes, page_table, palette,
    palette_set, picked_palettes, portrait, portraits, scene_font_block, scene_palettes, sprite_slots,
    toward_grey, vram_image, vram_job, window_7f)
