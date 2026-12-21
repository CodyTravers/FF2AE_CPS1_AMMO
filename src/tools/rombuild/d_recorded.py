"""Group D's recorded tables (tools/rombuild/recorded/d_*.tsv, format in d_screens.py): written from the Mesen
recordings and checked against them (development only; the chain reads only the tables and the ROM).

usage: python3 -I tools/rombuild/d_recorded.py make <ff2.sfc> [<table>...]
       python3 -I tools/rombuild/d_recorded.py check <ff2.sfc> [<table>...]

make: reads the recordings (out/ff2_title, captures/cont_*, the ending's dumps), identifies what each frame the
converters read shows (the loads, the map regions in the tilemaps, the ROM rows, the palette sources, the OAM
entries, the ROM cels in OBJ VRAM) and writes the tables. check: builds every screen of the tables from the ROM
(d_screens.Table.dump) and compares it with its recording on the bytes the converters read (READS below);
exit status 1 on any difference.
"""
import csv
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools", "convert"))
sys.path.insert(0, os.path.join(ROOT, "tools", "re"))
import d_screens as ds  # noqa: E402
import ff2_image as fi  # noqa: E402

TITLE = "out/ff2_title"
E3 = "captures/m3/stage6/ending/dumps_o3"
S50 = "captures/stages_2p/seg50/dumps"
LAYER_FIELDS = [f"bg{n}_{k}" for n in (1, 2, 3) for k in ("hs", "vs", "map", "chr", "dw")]
OBJ_FIELDS = ["objbase", "objoff", "objmode"]


def h(v, n=4):
    return "0x%0*x" % (n, v)


# ---- the recordings ----------------------------------------------------------------------------------

class Rec:
    """a recording's dump: vram, cgram, oam (bytes), regs (dict or None)"""

    def __init__(self, base, regs=None):
        self.base = base
        self.vram = open(base + ".vram", "rb").read()
        self.cgram = open(base + ".cgram", "rb").read()
        self.oam = open(base + ".oam", "rb").read() if os.path.exists(base + ".oam") else None
        self.regs = regs


_regs = {}


def title_regs(run):
    if run not in _regs:
        _regs[run] = {int(r["frame"]): r for r in csv.DictReader(open(os.path.join(TITLE, run, "regs.tsv")),
                                                                    delimiter="\t")}
    return _regs[run]


def title_rec(run, f):
    return Rec(os.path.join(TITLE, run, "video", "f%06d" % f), title_regs(run)[f])


# ---- identification ----------------------------------------------------------------------------------

def match_pages(rom, area, v, words=(0x5000, 0x5400, 0x5800, 0x5C00)):
    """[(vram word, region, [row0, rows])]: each tilemap screen as the area map's page of a region, all 0
    (region -1), or a run of a page's rows with the rest 0"""
    pt = fi.page_table(rom, area)
    out = []
    for w in words:
        seg = v[2 * w:2 * w + 0x800]
        if not any(seg):
            out.append((w, -1))
            continue
        hit = None
        for r, off in enumerate(pt):
            if off == 0xFFFF:
                continue
            page = ds.page_words(rom, area, r)
            if page == seg:
                hit = (w, r)
                break
            rows = [k for k in range(32) if seg[64 * k:64 * k + 64] == page[64 * k:64 * k + 64] and any(page[64 * k:64 * k + 64])]
            zero = [k for k in range(32) if not any(seg[64 * k:64 * k + 64])]
            if rows and sorted(rows + zero) == list(range(32)) and rows == list(range(rows[0], rows[-1] + 1)):
                hit = (w, r, rows[0], len(rows))
                break
        if hit is None:
            raise SystemExit(f"area {area}: tilemap screen {w:#x} is no page of the map")
        out.append(hit)
    return out


def text_rows(rom, v, rows):
    """the ROM rows FF2's queue ($80:8750) DMAs into a tilemap, (rom address, vram word, bytes) as the replay's
    dma_rom rows name them (out/rombuild/asset_map.tsv), each checked against the dump"""
    for a, w, n in rows:
        if fi.raw(rom, a, n) != v[2 * w:2 * w + n]:
            raise SystemExit(f"tilemap row {w:#x}: the dump does not hold {a:#x}")
    return list(rows)


def set_of(rom, c):
    for n in range(0x3540 // 192):
        if fi.palette_set(rom, n) == c[0x40:0x100]:
            return n
    return None


# ---- the tables --------------------------------------------------------------------------------------

def screen_rows(name, area, kind, regs=None, fields=(), pages=(), text=(), cg=()):
    rows = [f"screen\t{name}\t{area}\t{kind}"]
    for k in fields:
        rows.append(f"reg\t{name}\t{k}\t{regs[k]}")
    for p in pages:
        rows.append("\t".join(["page", name, h(p[0])] + [str(x) for x in p[1:]]))
    for a, w, n in text:
        rows.append(f"text\t{name}\t{h(a, 6)}\t{h(w)}\t{n}")
    for off, *src in cg:
        rows.append("\t".join(["cg", name, h(off, 2)] + [str(x) for x in src]))
    return rows


def make_title(rom):
    """the title's steady frame (7200): build_scores' and build_test_menu's fonts and colours"""
    rows = ["# FF2's title (area 23), the recordings out/ff2_title/logo and /menu (frames from power-on): the",
            "# registers, the BG1 / BG2 map regions, the text rows from bank $83, the CGRAM sources"]
    r = title_rec("logo", 7200)
    pset = set_of(rom, r.cgram)
    tm = [(0x83D534, 0x4E4C, 20), (0x83D54C, 0x4E8C, 22), (0x83D566, 0x4DFA, 4), (0x83D56E, 0x4EC5, 44),
          (0x83D59E, 0x4EE5, 44), (0x83D5CE, 0x4F06, 40), (0x83D810, 0x4E4A, 2)]
    rows += screen_rows("logo/f007200", 23, "title", r.regs, LAYER_FIELDS + OBJ_FIELDS,
                        match_pages(rom, 23, r.vram, (0x5000, 0x5C00)), text_rows(rom, r.vram, tm),
                        [(0x00, "load", "hud"), (0x20, "load", "title_text"), (0x40, "set", pset)])
    return rows + make_title_script(rom)


def title_steps():
    """build_title_screen's script from the recordings, as its capture mode picks it: [(frame, BG1 x,
    (run, frame) of the sprites or None, (run, frame) of the colours or None)], offset, the slide's start"""
    import build_title_screen as bt
    cap, menu = os.path.join(TITLE, "logo"), os.path.join(TITLE, "menu")
    R1, R2 = title_regs("logo"), title_regs("menu")
    offset = bt.slide_start(R2) - bt.slide_start(R1)
    dumped = sorted(h for h in R1 if bt.T0 - 40 <= h < bt.T1 + 40 and bt.dump(cap, h) is not None)
    logo_x0 = min(f for f in range(bt.T0, bt.T1) if int(R1[f]["bg1_hs"]) == 256)
    steps = []
    for f in range(bt.T0, bt.T1):
        if bt.dump(menu, f + offset) is not None and f + offset in R2:
            src = ("menu", f + offset), ("menu", f + offset)
        else:
            def same(key):
                hs_ = [h for h in dumped if R1[h][key] == R1[f][key]]
                return min(hs_, key=lambda h: (abs(h - f), h > f)) if hs_ else None
            h_oam, h_cg = same("oam_sum"), same("cg_sum")
            if h_oam is None:
                g = f - ((f - 6600) % 8)
                h_oam = next((h for h in (f, g, g - 4) if h in dumped), None)
            src = (("logo", h_oam), ("logo", h_cg if h_cg is not None else h_oam)) if h_oam is not None else (None, None)
        hs = int((R2.get(f + offset) or R1[f])["bg1_hs"])
        if f < logo_x0:
            hs = 256
        steps.append((f, hs) + src)
    return steps, offset, bt.slide_start(R1)


def ident_title_row(rom, got, obj):
    """a title CGRAM row as cg sources: a palette id (OBJ rows) or a palette set's row 2 (the metal 2's BG
    palette), faded by f; a row whose colours from c on are still the fade before ([src, (src from c)])"""
    sl = slice(2, 32) if obj else slice(0, 32)
    srcs = [("pid", p) for p in range(0x48)] if obj else [("setrow", n, 0) for n in range(0x3540 // 192)]

    def data(src, f):
        d = fi.palette(rom, src[1]) if src[0] == "pid" else fi.palette_set(rom, src[1])[0:32]
        return fi.fade(d, f) if f else d
    for f in range(32):
        for src in srcs:
            if data(src, f)[sl] == got[sl]:
                return [src + (("fade", f) if f else ())]
    for f in range(32):                          # caught part way: colours 1..c - 1 at fade f, c on at fade g
        for src in srcs:
            a = data(src, f)
            c = next((c for c in range(1, 16) if a[2 * c:2 * c + 2] != got[2 * c:2 * c + 2]), 16)
            if c == 1 or a[sl.start:2 * c] != got[sl.start:2 * c]:
                continue
            for g in range(32):
                if data(src, g)[2 * c:] == got[2 * c:]:
                    return [src + (("fade", f) if f else ()), src + (("fade", g) if g else ()) + ("from", c)]
    raise SystemExit(f"title palette {got.hex()} not identified")


def make_title_script(rom):
    import build_title_screen as bt
    from snes_ppu import oam_entries
    steps, offset, slide = title_steps()
    rows = ["# the title's script (build_title_screen.py --rom): tparam / tstep (format in d_screens.py), then per",
            "# dump the sprites' registers, the OAM entries over the flame's box, their ROM cels, and the CGRAM rows",
            "# read (the metal 2's BG palette 2, the flame's sprite palettes)",
            f"tparam\toffset\t{offset}", f"tparam\tslide\t{slide}"]
    x0, y0, x1, y1 = bt.FLAME_BOX

    def in_box(e):
        return any(x0 <= e["x"] + dx < x1 and y0 <= (e["y"] + dy + 1) & 0xFF < y1
                   for dx in range(e["w"]) for dy in range(e["h"]))
    need = {}                                    # (run, frame): [sprites?, OBJ palettes wanted]
    for f, hs, so, sc in steps:
        rows.append("\t".join(["tstep", str(f), str(hs)] + ["%s/f%06d" % x if x else "-" for x in (so, sc)]))
        if so is None:
            continue
        r = title_rec(*so)
        es = [e for e in oam_entries(r.oam, int(r.regs["objmode"])) if in_box(e)]
        need.setdefault(so, [False, set()])[0] = True
        need.setdefault(sc, [False, set()])[1] |= {e["pal"] for e in es}
    for (run, fr), (sprites, pals) in sorted(need.items()):
        r = title_rec(run, fr)
        name = "%s/f%06d" % (run, fr)
        rows.append(f"screen\t{name}\t23\t-")
        cg = [(0x40,) + s for s in ident_title_row(rom, r.cgram[0x40:0x60], False)]
        for p in sorted(pals):
            cg += [(0x100 + 32 * p,) + s for s in ident_title_row(rom, r.cgram[0x100 + 32 * p:0x120 + 32 * p], True)]
        for off, *src in cg:
            rows.append("\t".join(["cg", name, h(off, 2)] + [str(x) for x in src]))
        if sprites:
            for k in OBJ_FIELDS:
                rows.append(f"reg\t{name}\t{k}\t{r.regs[k]}")
            for e in oam_rows(r.oam, int(r.regs["objmode"]), in_box):
                rows.append("\t".join(["oam", name] + [str(e[0]), h(e[1], 3), str(e[2]), h(e[3], 2), h(e[4], 2), str(e[5])]))
            es = [e for e in oam_entries(r.oam, int(r.regs["objmode"])) if in_box(e)]
            words = [w for e in es for w in entry_words(e, int(r.regs["objbase"]), int(r.regs["objoff"]))]
            for w, a, n in obj_sources(rom, r.vram, words):
                rows.append(f"obj\t{name}\t{h(w)}\t{h(a, 6)}\t{n}")
    return rows


def make_ending(rom):
    rows = ["# the ending's pictures (build_ending_pics.py --rom): per scene the dump it was converted from (the",
            "# log's label), the screen's loads, the tilemap screens BG1 ($5000 / $5400) and BG2 ($5800 / $5C00) hold",
            "# (the area map's page of a region, -1 empty, or a run of its rows), the logo's rows from bank $83, the",
            "# CGRAM loads and the palette set ($80:8E32); 'pick' gives the scene's area and the BG1 / BG2 map",
            "# columns kept of FF2's 512 (our choice: '-' all, 'a' a to a + 255, 'a-b')"]
    scenes = [(32, S50 + "/a32_win0_0_f305992", "-", "-"), (33, S50 + "/a33_play_f306565", "-", "-"),
              (34, E3 + "/a34_f307300", "0", "256"), (35, E3 + "/a35_f311000", "0", "224"),
              (36, E3 + "/a36_f312200", "0", "320-527"), (24, E3 + "/a24_f312650", "0", "0")]
    for area, base, s1, s2 in scenes:
        r = Rec(base)
        name = os.path.basename(base)
        logo = area == 24
        text = text_rows(rom, r.vram, [(0x83D82A + 24 * k, 0x5800 + (22 + k) * 32 + 10, 24) for k in range(3)]) if logo else []
        v = bytearray(r.vram)
        for a, w, n in text:                       # the rows' cells over the map screens (written after them)
            v[2 * w:2 * w + n] = bytes(n)
        rows += screen_rows(name, area, "ending_logo" if logo else "ending", pages=match_pages(rom, area, v),
                            text=text, cg=[(0x00, "load", "hud"), (0x20, "load", "bg3_e480" if logo else "title_text"),
                                           (0x40, "set", set_of(rom, r.cgram))])
        rows.append(f"pick\t{name}\t{area}\t{s1}\t{s2}")
    return rows


# ---- the continue screen (cont_art.py) -----------------------------------------------------------------

CONT = "captures"
CONT_SCENES = {"m": 0, "h": 1, "c": 2, "mh": 3, "mc": 4, "hm": 5, "hc": 6, "cm": 7, "ch": 8}   # $83:D92E's order
LAYER0 = [f"bg0_{k}" for k in ("hs", "vs", "map", "chr", "dw", "dh")]
LAYER1 = [f"bg1_{k}" for k in ("hs", "vs", "map", "chr", "dw", "dh")]
LAYER2 = [f"bg2_{k}" for k in ("hs", "vs", "map", "chr", "dw", "dh")]
OAMF = ["oamMode", "oamBase"]
WATERFALL = [("1p", r) for r in range(1640, 1760, 2)]
PORTRAITS = [("1p_change", r) for r in (216, 296, 352)]


def cont_rec(cap, rel):
    import cont_art as ca
    vram, cg, oam, regs = ca.Cap(CONT, cap).dump(rel)
    r = Rec.__new__(Rec)
    r.base, r.vram, r.cgram, r.oam, r.regs = f"{CONT}/cont_{cap}/video/f{rel:06d}", vram, cg, oam, regs
    return r


def oam_rows(oam, mode, keep):
    """the OAM entries the converter selects (keep: its test of an entry, as snes_ppu.oam_entries gives it):
    [(index, x 9 bits, y, tile byte, attr, large)]; the others it would skip are left parked"""
    from snes_ppu import oam_entries
    out = []
    for e in oam_entries(oam, mode):
        if keep(e):
            i = e["i"]
            hi = (oam[512 + i // 4] >> (2 * (i % 4))) & 3
            out.append((i, oam[4 * i] | (hi & 1) << 8, oam[4 * i + 1], oam[4 * i + 2], oam[4 * i + 3], hi >> 1))
    return out


def entry_words(e, base, offset=0x1000):
    """the OBJ VRAM words of an entry's 8 x 8 tiles (as snes_ppu / cont_art decode them)"""
    out = []
    for ty in range(e["h"] // 8):
        for tx in range(e["w"] // 8):
            t = e["tile"]
            n = (t & 0x100) | ((((t >> 4) + ty) & 0x0F) << 4) | (((t & 0x0F) + tx) & 0x0F)
            out.append((base + (n & 0xFF) * 16 + (offset if n & 0x100 else 0)) & 0x7FFF)
    return out


_rom_cels = {}


def obj_sources(rom, vram, words):
    """[(vram word, rom address, bytes)]: each 128-byte piece (4 tiles, the cel uploader's DMA unit) holding
    one of the tile words, found in the ROM's cel banks ($93-$A7, else anywhere); a piece not found whole
    falls back to its 32-byte tiles"""
    from ff2_unpack import lorom_off
    lo = lorom_off(0x938000)

    def find(seg):
        i = rom.find(seg, lo)
        if i < 0:
            i = rom.find(seg)
        if i < 0:
            return None
        return 0x800000 | (i // 0x8000) << 16 | 0x8000 + i % 0x8000

    out = []
    for pw in sorted({w & ~0x3F for w in words}):
        a = find(vram[2 * pw:2 * pw + 128])
        if a is not None:
            out.append((pw, a, 128))
            continue
        for tw in sorted({w for w in words if w & ~0x3F == pw}):
            a = find(vram[2 * tw:2 * tw + 32])
            if a is None:
                raise SystemExit(f"OBJ tile {tw:#x} not in the ROM")
            out.append((tw, a, 32))
    return out


def ident_pal(rom, got, obj):
    """a 32-byte CGRAM row as (source...) for a cg row: a palette id (colours 1-15 for OBJ rows)"""
    sl = slice(2, 32) if obj else slice(0, 32)
    for pid in range(0x48):
        if fi.palette(rom, pid)[sl] == got[sl]:
            return ("pid", pid)
    raise SystemExit(f"palette {got.hex()} not identified")


def cont_screen(rom, cap, rel, fields, kind="continue", oam=None, objs=None, cg=(), pages=(), block=None, big=None):
    r = cont_rec(cap, rel)
    name = f"{cap}/f{rel:06d}"
    rows = screen_rows(name, 25, kind, r.regs, fields, pages=pages, cg=cg)
    if block:
        rows.append("\t".join(["block", name] + [str(v) if i else h(v) for i, v in enumerate(block)]))
    if big:
        rows.append(f"bigtext\t{name}\t{h(big[0])}\t{h(big[1], 2)}\t{h(big[2], 2)}\t{h(big[3])}")
    if oam:
        for e in oam_rows(r.oam, int(r.regs["oamMode"]), oam):
            rows.append("\t".join(["oam", name] + [str(e[0]), h(e[1], 3), str(e[2]), h(e[3], 2), h(e[4], 2), str(e[5])]))
    if objs:
        from snes_ppu import oam_entries
        es = [e for e in oam_entries(r.oam, int(r.regs["oamMode"])) if objs(e)]
        words = [w for e in es for w in entry_words(e, int(r.regs["oamBase"]))]
        for w, a, n in obj_sources(rom, r.vram, words):
            rows.append(f"obj\t{name}\t{h(w)}\t{h(a, 6)}\t{n}")
    return rows


def make_continue(rom):
    import cont_art as ca
    rows = ["# FF2's continue screen (area 25, cont_art.py --rom), the recordings captures/cont_*: per dump the",
            "# registers read, the picture ($83:D92E's record: the map block and the palette set), the CGRAM sources,",
            "# the OAM entries, the ROM cels in OBJ VRAM, the water's map region, GAME OVER ($80:E90D); headimg: the",
            "# head cel image each animation record takes (cont_art.head_cels as the recordings gave it)"]
    base_cg = [(0x00, "load", "hud"), (0x08, "load", "contfont")]
    for nm, sc in CONT_SCENES.items():
        rel = ca.SCENE_REL[1 if len(nm) == 1 else 2]
        if not os.path.isdir(os.path.join(CONT, "cont_scene_" + nm)):
            continue
        rec = fi.raw(rom, 0x83D92E + 5 * sc, 5)
        x, y, pset = rec[0] | rec[1] << 8, rec[2] | rec[3] << 8, rec[4]
        rows += cont_screen(rom, "scene_" + nm, rel, LAYER0 + OAMF, oam=lambda e: e["pal"] in (4, 5), cg=base_cg + [(0x40, "set", pset)],
                            block=(0x5000 + 4 * 32 + 6, x, y, 20, 16))
    r = cont_rec("1p", 2296)
    rows += cont_screen(rom, "1p", 2296, LAYER1, cg=base_cg + [(0x40, "set", set_of(rom, r.cgram))],
                        pages=match_pages(rom, 25, r.vram, (0x5800,)))
    # the continue font (1p 1700, continue_font) is a waterfall dump too: its screen below
    rows += cont_screen(rom, "1p", 2500, LAYER2, kind="continue_over", cg=base_cg, big=(0xE59C, 0x0E, 0x20, 0x4D40))
    for cap, rel in WATERFALL:
        r = cont_rec(cap, rel)
        fall = lambda e: e["pal"] == 6 and 56 <= e["x"] < 88 and e["y"] < 224  # noqa: E731  (cont_art.waterfall's column)
        rows += cont_screen(rom, cap, rel, OAMF, oam=fall, objs=fall,
                            cg=base_cg + [(0x1C0,) + ident_pal(rom, r.cgram[0x1C0:0x1E0], True)])
    from build_sandbox_assets import frame_pixels
    from ff2_sprites import Rom
    rr = Rom.__new__(Rom)
    rr.b = rom
    for ch in range(3):                         # the head cels as the recordings gave them, against the ROM's
        cels, idle, relief, hold = ca.head_cels(rom, CONT, ch)
        draw = {f: dict(sorted(frame_pixels(rr, rr.off(ca.HEAD_GFX), 0x830000 | f)[0].items())) for f in cels}
        for f, (pens, cols) in sorted(cels.items()):
            if pens != draw[f]:
                g = [g for g in sorted(cels) if draw[g] == pens]
                if len(g) != 1:
                    raise SystemExit(f"head {ch} cel {f:#x}: its image is no record's")
                rows.append(f"headimg\t{ch}\t{h(f)}\t{h(g[0])}")
    for cap, rel in PORTRAITS:
        r = cont_rec(cap, rel)
        from snes_ppu import oam_entries
        e = [e for e in oam_entries(r.oam, int(r.regs["oamMode"])) if e["w"] == 32 and 0 <= e["x"] < 32 and 24 <= e["y"] < 40][0]
        box = lambda q: q["w"] == 32 and 0 <= q["x"] < 32 and 24 <= q["y"] < 40  # noqa: E731  (cont_art.portraits)
        rows += cont_screen(rom, cap, rel, OAMF, oam=box, objs=box,
                            cg=[(0x100 + 32 * e["pal"],) + ident_pal(rom, r.cgram[0x100 + 32 * e["pal"]:0x120 + 32 * e["pal"]], True)])
    return rows


TABLES = {"d_title.tsv": make_title, "d_ending_pics.tsv": make_ending, "d_continue.tsv": make_continue}


# ---- the check: the bytes each converter reads -------------------------------------------------------

def bg_window(v, regs, n, bpp):
    """(tilemap byte addresses, character byte addresses) a layer's 256 x 224 window reads"""
    q = {k: int(regs[f"bg{n}_{k}"]) if k != "dw" else regs[f"bg{n}_dw"] == "true" for k in ("hs", "vs", "map", "chr", "dw")}
    tw = 64 if q["dw"] else 32
    maps, chrs = set(), set()
    for y in range(0, 224):
        ty = ((q["vs"] + 1 + y) % 256) // 8
        for x in range(0, 256, 8):
            tx = ((q["hs"] + x) % (tw * 8)) // 8
            a = ((q["map"] + (tx // 32) * 0x400 + ty * 32 + tx % 32) * 2) & 0xFFFF
            maps |= {a, a + 1}
            t = (v[a] | v[a + 1] << 8) & 0x3FF
            chrs |= {(q["chr"] * 2 + t * 8 * bpp + i) & 0xFFFF for i in range(8 * bpp)}
    return maps, chrs


def reads_title_steady(rec):
    """build_scores / build_test_menu / build_title_screen at 7200: BG1 / BG2's windows, the ASCII font
    (BG3 characters $00-$7F), the TM's words and characters, BG palettes 0-7"""
    v = rec.vram
    m1, c1 = bg_window(v, rec.regs, 1, 4)
    m2, c2 = bg_window(v, rec.regs, 2, 4)
    tm = {2 * (0x4C00 + 15 * 32 + 26) + i for i in range(4)}
    tmc = set()
    for a in (2 * (0x4C00 + 15 * 32 + 26), 2 * (0x4C00 + 15 * 32 + 27)):
        t = (v[a] | v[a + 1] << 8) & 0x3FF
        tmc |= {0x8000 + 16 * t + i for i in range(16)}
    font = set(range(0x8000, 0x8800))
    return m1 | c1 | m2 | c2 | tm | tmc | font, set(range(0x100)), set()


def reads_ending(rec, pick):
    v = rec.vram
    out = set(range(0xA000, 0xC000))
    for a in range(0xA000, 0xC000, 2):
        t = (v[a] | v[a + 1] << 8) & 0x3FF
        out |= {t * 32 + i for i in range(32)}
    return out, set(range(0x100)), set()


def claimed(table, name, built):
    """the bytes a screen's own rows claim (vram, cgram, oam sets): the tilemap cells its page / block / text /
    bigtext rows write and the characters those cells show (4 bpp at character base 0 for the BG1 / BG2 maps
    $5000-$5FFF, 2 bpp at $4000 for BG3's $4C00-$4FFF), its OBJ pieces, the CGRAM its cg rows write, its OAM
    entries (each one's 4 bytes and its 2 high bits)"""
    s = table.screens[name]
    v = built[0]
    cells = set()
    for p in s["pages"]:
        cells |= {p[0] + i for i in range(0x400)}
    for word, x, y, cols, rows in s.get("block", ()):
        cells |= {word + 32 * r + c for r in range(rows) for c in range(cols)}
    for a, word, n in s["text"]:
        cells |= {word + i for i in range(n // 2)}
    for string, x, y, word in s.get("bigtext", ()):
        cells |= {word + o // 2 for o in ds.big_letters(table_rom, string, x, y)}
    vr = set()
    for w in cells:
        vr |= {2 * w, 2 * w + 1}
        t = (v[2 * w] | v[2 * w + 1] << 8) & 0x3FF
        if 0x5000 <= w < 0x6000:
            vr |= {t * 32 + i for i in range(32)}
        elif 0x4C00 <= w < 0x5000:
            vr |= {0x8000 + t * 16 + i for i in range(16)}
    for word, a, n in s["obj"]:
        vr |= {2 * word + i for i in range(n)}
    cr = set()
    for off, src in s["cg"]:                      # (an OBJ palette's colour 0 is never shown: not compared)
        k = 2 * int(src[src.index("from") + 1]) if "from" in src else 2 if off >= 0x100 else 0
        cr |= {off + i for i in range(k, len(ds.cg_source(table_rom, off, src)))}
    orr = set()
    for i in s["oam"]:
        orr |= {4 * i + k for k in range(4)}
    return vr, cr, orr


table_rom = None


def compare(rom, table, name, rec, reads):
    vr, cr, orr = reads
    bv, bc, bo, br = table.dump(rom, name)
    bad = [("vram", a) for a in sorted(vr) if bv[a] != rec.vram[a]]
    bad += [("cgram", a) for a in sorted(cr) if bc[a] != rec.cgram[a]]
    bad += [("oam", a) for a in sorted(orr) if bo[a] != rec.oam[a]]
    for i in table.screens[name]["oam"]:             # the entry's high bits (x bit 8, size)
        sh = 2 * (i % 4)
        if (bo[512 + i // 4] >> sh) & 3 != (rec.oam[512 + i // 4] >> sh) & 3:
            bad.append(("oam hi", i))
    if rec.regs is not None:
        bad += [("reg " + k, 0) for k, v in br.items() if rec.regs[k] != v]
    return len(vr) + len(cr) + len(orr), bad


def check_heads(rom, t):
    """the headimg rows against the recordings: cont_art.head_cels from the captures equals head_cels_rom"""
    import cont_art as ca
    bad = 0
    for ch in range(3):
        ca.SOURCE = None
        want = ca.head_cels(rom, CONT, ch)
        ca.use_rom(rom, t)
        got = ca.head_cels(rom, "-", ch)
        ca.SOURCE = None
        ok = want[1:] == got[1:] and want[0].keys() == got[0].keys() and all(
            list(want[0][f][0].items()) == list(got[0][f][0].items()) and want[0][f][1] == got[0][f][1] for f in want[0])
        print(f"d_continue.tsv head cels {ca.NAMES[ch]}: {len(want[0])} cels, " + ("equal" if ok else "DIFFER"))
        bad += not ok
    return bad


def check(rom, names):
    global table_rom
    table_rom = rom
    fails = 0
    for tname in names:
        t = ds.Table(ds.recorded(tname))
        for name in t.order:
            if tname == "d_title.tsv":
                run, f = name.split("/")
                rec = title_rec(run, int(f[1:]))
                reads = reads_title_steady(rec) if name == "logo/f007200" else claimed(t, name, t.dump(rom, name))
            elif tname == "d_ending_pics.tsv":
                base = (S50 if name.startswith(("a32", "a33")) else E3) + "/" + name
                rec = Rec(base)
                reads = reads_ending(rec, t.screens[name]["extra"]["pick"][0])
                pk = t.screens[name]["extra"]["pick"][0]
                if os.path.exists(base + ".scroll"):
                    want = open(base + ".scroll").read().split()
                    if want != pk[1:]:
                        print(f"{tname} {name}: pick {pk[1:]} != .scroll {want}")
                        fails += 1
                elif pk[1:] != ["-", "-"]:
                    print(f"{tname} {name}: pick {pk[1:]}, no .scroll")
                    fails += 1
            elif tname == "d_continue.tsv":
                cap, f = name.split("/f")
                rec = cont_rec(cap, int(f))
                vr, cr, orr = claimed(t, name, t.dump(rom, name))
                if name == "1p/f001700":                 # cont_art.continue_font's characters
                    for ch in "CONTINUEPLAYERSELECT0123456789":
                        for k in (0, 0x40):
                            vr |= {0x8000 + (0x100 + ord(ch) - 0x20 + k) * 16 + i for i in range(16)}
                    cr |= set(range(8, 16))
                reads = vr, cr, orr
            else:
                raise SystemExit(f"no check for {tname}")
            n, bad = compare(rom, t, name, rec, reads)
            print(f"{tname} {name}: {n} bytes compared, {len(bad)} differ" + (f" (first {bad[:4]})" if bad else ""))
            fails += bool(bad)
        if tname == "d_continue.tsv":
            fails += check_heads(rom, t)
        if tname == "d_title.tsv":
            steps, offset, slide = title_steps()
            want = [(f, hs) + tuple("%s/f%06d" % x if x else "-" for x in (so, sc)) for f, hs, so, sc in steps]
            ok = want == list(t.rows["tstep"]) and dict(t.rows["tparam"]) == dict(offset=offset, slide=slide)
            print(f"{tname} script: {len(want)} steps, offset {offset}, slide {slide}: " + ("equal" if ok else "DIFFER"))
            fails += not ok
    return fails


def main():
    mode, rom_path = sys.argv[1:3]
    names = sys.argv[3:] or list(TABLES)
    os.chdir(ROOT)
    rom = fi.load_rom(rom_path)
    if mode == "make":
        for n in names:
            rows = TABLES[n](rom)
            open(ds.recorded(n), "w").write("\n".join(rows) + "\n")
            print(f"{n}: {len(rows)} rows")
    elif mode == "check":
        sys.exit(1 if check(rom, names) else 0)
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main()
