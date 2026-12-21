"""The stage backgrounds' inputs from ff2.sfc (step 2.1, group A): the work RAM, VRAM and CGRAM images a
recorded moment inside an area holds, built from the ROM image layer (ff2_image.py) and the committed table
tools/rombuild/recorded/a_stage.tsv (numbers about the recorded run: camera values, kept block copies, which
palette set / cycle state / pick / sprite id each CGRAM row held). Nothing here reads a capture.

The converters (render_area_map, build_stage_assets / build_sandbox_assets, measure_stages,
build_later_areas) read a moment's work RAM, VRAM and CGRAM at these addresses only:

  work RAM  $AB3D / $AB41 camera x / y, $AB45 / $AB49 second layer x / y, $AB5E second layer mode (the
            moment's values, recorded); $AB67 the page table (page_table, $80:9031); $D62D the block table
            (only its largest block number is read: the cells' size); $E000 the cells (area_cells, $80:A620)
            and the word after them (a cell read past the last block touches it; recorded); bank $7F
            ($10000-$1FFFF): bank_7f below; $7F:8000 / $7F:C000 the boot blocks (palette sets, cycles, picks)
  VRAM      the BG1 / BG2 characters at word 0 (the area's graphics, $80:A56F); area 10's BG1 tilemap rows
            0-16 (its band, build_later_areas.build_band): the map's columns the column writer put there
  CGRAM     BG palettes 0-7 (the rows the maps draw), sprite palettes 8-15 (build_sandbox_assets' --cgram
            report)

Table rows (tab-separated, decimal; # comments):

    area   <name> <area>
    cam    <name> <cam_x> <cam_y> <cam2_x> <cam2_y> <mode $AB5E> <word after the cells>
    kept   <name> <src_x> <src_y> <dst_x> <dst_y> <width> <rows>      a kept $80:A340 copy made before the
                                                                      moment, in order
    pal    <name> <row 0-15> <source> <n> [<k>]                       the CGRAM row's colours: source set
                                                                      (palette set n), cycle (state n), pick
                                                                      (PALETTE_PICKS[n], choice k), hud
                                                                      ($83:DC70 row n), bonus (hud row 1 with
                                                                      $83:DCB0 at $30), sprite (palette id n),
                                                                      zero
    band   <name> <tilemap word> <chr word> <64 wide> <first column>  BG1's tilemap (the .ppu's map, chr,
                                                                      dw): its rows 0-16 hold the map's 64
                                                                      columns from the first (wrapped)

A moment's name is the recording it was measured on (the capture's dump base name, which build_later_areas'
report prints); the later areas' colour states are moments named a<NN>.s<i>.
"""
import os

import ff2_image as fi

HERE = os.path.dirname(os.path.abspath(__file__))
TABLE = os.path.join(HERE, "recorded", "a_stage.tsv")
STAGE1_SCREEN = "play, stage 1 (licence at $4800)"
BAND_ROWS = 17                    # BG1 lines 0-135 ($84:F25B's split)


def load(path=TABLE):
    """{name: dict(area, cam, cam2, mode, tail, kept=[...], pal={row: (source, n, k)}, band)}; a moment
    without a cam row is a VRAM / CGRAM moment only"""
    out = {}

    def m(name):
        return out.setdefault(name, dict(area=None, kept=[], pal={}, band=None))
    for line in open(path):
        if not line.strip() or line.startswith("#"):
            continue
        f = line.rstrip("\n").split("\t#")[0].split("\t")
        r = m(f[1])
        if f[0] == "area":
            r["area"] = int(f[2])
        elif f[0] == "cam":
            v = [int(x) for x in f[2:]]
            r.update(cam=(v[0], v[1]), cam2=(v[2], v[3]), mode=v[4], tail=v[5])
        elif f[0] == "kept":
            r["kept"].append(tuple(int(x) for x in f[2:8]))
        elif f[0] == "pal":
            r["pal"][int(f[2])] = (f[3], int(f[4]), int(f[5]) if len(f) > 5 else 0)
        elif f[0] == "band":
            r["band"] = tuple(int(x) for x in f[2:6])
        else:
            raise SystemExit(f"{path}: bad row {line!r}")
    return out


def bank_7f(rom, area, kept=()):
    """Bank $7F as the area's load leaves it, with the kept block copies made since: $80:A56F unpacks the
    graphics packs from $7F:0020 ($7F:0000-$001F zeroed), $80:A5F7 then unpacks the map over them from
    $7F:0000 (a page past the map's end still holds the graphics), the boot blocks lie at $7F:8000 /
    $7F:C000; each kept copy ($80:A340 with $2029 set) moves width x rows map words through the page
    table, as check_image_layer.replay_map."""
    bank = bytearray(0x10000)
    g = fi.area_gfx(rom, area)
    bank[:len(g)] = g
    m = fi.area_map(rom, area)
    bank[:len(m)] = m
    for base, blk in ((0x8000, fi.boot_7f8000(rom)), (0xC000, fi.boot_7fc000(rom))):
        bank[base:base + len(blk)] = blk
    pages = fi.page_table(rom, area)

    def at(x, y):
        p = pages[((y >> 8) & 7) * 32 + ((x >> 8) & 31)]
        return None if p == 0xFFFF else p + (((y & 255) >> 3) * 32 + ((x & 255) >> 3)) * 2
    for sx, sy, dx, dy, width, rows in kept:
        for ty in range(rows):
            for tx in range(width):
                s, d = at(sx + tx * 8, sy + ty * 8), at(dx + tx * 8, dy + ty * 8)
                if s is not None and d is not None and d + 2 <= len(m):
                    bank[d:d + 2] = bank[s:s + 2]
    return bank


def wram(rom, mo):
    """The 128 KB work RAM image of a moment (the addresses in the module doc; everything else 0)."""
    a = mo["area"]
    w = bytearray(0x20000)

    def put16(addr, v):
        w[addr], w[addr + 1] = v & 0xFF, (v >> 8) & 0xFF
    put16(0xAB3D, mo["cam"][0])
    put16(0xAB41, mo["cam"][1])
    put16(0xAB45, mo["cam2"][0])
    put16(0xAB49, mo["cam2"][1])
    w[0xAB5E] = mo["mode"]
    for i, p in enumerate(fi.page_table(rom, a)):
        put16(0xAB67 + 2 * i, p)
    cells = fi.area_cells(rom, a)
    n = len(cells) // 0x200                        # the block table: blocks 0 .. n - 1, the rest $FF
    for i in range(128):
        w[0xD62D + 2 * i] = i if i < n else 0xFF
        w[0xD62E + 2 * i] = 0
    w[0xE000:0xE000 + len(cells)] = cells
    put16(0xE000 + len(cells), mo["tail"])
    w[0x10000:0x20000] = bank_7f(rom, a, mo["kept"])
    return bytes(w)


def vram(rom, mo):
    """VRAM of a moment: the area's play screen (ff2_image.SCREENS; stage 1 keeps the licence at $4800), plus
    the band's BG1 tilemap rows where the table names one. VRAM no load of the screen writes is 0 (area 6's
    page past its map's end draws such characters: see docs/rombuild_step21_a.md)."""
    a = mo["area"]
    img, _ = fi.area_vram(rom, a, STAGE1_SCREEN if a <= 2 else "play")
    img = bytearray(img)
    if mo.get("band"):
        tmap, _, _, x0 = mo["band"]
        bank = bank_7f(rom, a, mo["kept"])
        pages = fi.page_table(rom, a)
        for X in range(x0, x0 + 64):
            tx = X & 63
            for ty in range(BAND_ROWS):
                p = pages[((ty >> 5) & 7) * 32 + ((X >> 5) & 31)]
                v = 0 if p == 0xFFFF else bank[p + ((ty & 31) * 32 + (X & 31)) * 2] | \
                    bank[p + ((ty & 31) * 32 + (X & 31)) * 2 + 1] << 8
                o = ((tmap + (tx // 32) * 0x400 + ty * 32 + (tx % 32)) * 2) & 0xFFFF
                img[o], img[o + 1] = v & 0xFF, v >> 8
    return bytes(img)


def pal_row(rom, row, src):
    """32 bytes of CGRAM row `row` from a table source (source, n, k)."""
    kind, n, k = src
    if kind == "set":
        return fi.palette_set(rom, n)[32 * (row - 2):32 * (row - 1)]
    if kind == "cycle":
        return fi.cycle_state(rom, n)[0 if row == 2 else 1]
    if kind == "pick":
        _, base, step, _, _ = fi.PALETTE_PICKS[n]
        return fi.window_7f(rom, base + step * k, 32)
    if kind == "hud":
        return fi.hud_palettes(rom)[32 * n:32 * n + 32]
    if kind == "bonus":
        h = fi.hud_palettes(rom)[32:64]
        return h[:16] + fi.bonus_palette(rom) + h[24:]
    if kind == "sprite":
        return fi.palette(rom, n)
    if kind == "zero":
        return bytes(32)
    raise ValueError(kind)


def cgram(rom, mo):
    """512 bytes: each row the table names, the others 0."""
    c = bytearray(512)
    for row, src in mo["pal"].items():
        c[32 * row:32 * row + 32] = pal_row(rom, row, src)
    return bytes(c)


def sources(rom, row):
    """Every table source a CGRAM row can hold: [((source, n, k), 32 bytes)], FF2's own loads first."""
    out = []
    if row < 2:
        out.append((("hud", row, 0), pal_row(rom, row, ("hud", row, 0))))
    if row == 1:
        out.append((("bonus", 0, 0), pal_row(rom, 1, ("bonus", 0, 0))))
    if 2 <= row <= 7:
        for n in range(0x3540 // 192):
            out.append((("set", n, 0), fi.palette_set(rom, n)[32 * (row - 2):32 * (row - 1)]))
    if row in (2, 6):
        for s in range(3):
            out.append((("cycle", s, 0), fi.cycle_state(rom, s)[0 if row == 2 else 1]))
    for i, (_, base, step, n, r) in enumerate(fi.PALETTE_PICKS):
        if r == row:
            for k in range(n):
                a = base + step * k
                if (a & 0xFFFF) + 32 <= 0x8000 + len(fi.boot_7f8000(rom)):
                    out.append((("pick", i, k), fi.window_7f(rom, a, 32)))
    if row >= 8:
        out += [(("sprite", L, 0), fi.palette(rom, L)) for L in range(0x48)]
    return out
