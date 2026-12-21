"""Write and check the step 2.3 tables (development only: reads the recordings).

usage: python3 -I tools/rombuild/rb23_recorded.py make  <ff2.sfc> [select|intro]...
       python3 -I tools/rombuild/rb23_recorded.py check <ff2.sfc> [select|intro]...

make writes tools/rombuild/recorded/rb23_select.tsv (from captures/sel_maki/video/f00800 and the three select
screenshots) and rb23_intro.tsv (from out/ff2_intro/every1, every2). check rebuilds every screen from the ROM
and the table (rb23_screens) and compares it with the recordings on what the converters read:

- select: the background layers' render against build_select's splice of the three screenshots (every
  pixel), and the cursor frames (frame_image) against the dump's;
- intro: per frame 368-6611 every regs.tsv field build_intro reads; per dump 367-6610 the BG1 / BG2 / BG3
  tilemaps, the character bytes of every tile they show, all of CGRAM, and over the eye flames (6366-6610)
  the OAM entries build_intro keeps and the OBJ characters they show; window 1 at line 112.
"""
import csv
import hashlib
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools", "convert"))
import d_screens as ds  # noqa: E402
import d_recorded as dr  # noqa: E402
import ff2_image as fi  # noqa: E402
import rb23_screens as rs  # noqa: E402
from ff2_unpack import lorom_off  # noqa: E402
from snes_ppu import oam_entries  # noqa: E402

h = dr.h

# ---- the select screen -------------------------------------------------------------------------------

SEL = "captures/sel_maki/video/f00800"
SEL_NAME = "sel/f000800"
SEL_BG = ["0:88:captures/sel_maki/shots/f000800.png", "88:168:captures/sel_carlos/shots/f000768.png",
          "168:256:captures/sel_carlos/shots/f000800.png"]
SEL_FIELDS = [f"bg{n}_{k}" for n in (0, 1, 2) for k in ("hs", "vs", "map", "chr", "dw", "dh")]
SEL_AREA = 24
FRAME_PAL = 6


def sel_regs():
    return {int(r["frame"]): r for r in csv.DictReader(open(os.path.join(os.path.dirname(SEL), "regs.tsv")),
                                                        delimiter="\t")}


def make_select(rom):
    rec = dr.Rec(SEL, sel_regs()[800])
    v, c = rec.vram, rec.cgram
    pages = dr.match_pages(rom, SEL_AREA, v)
    cg, want = [], bytearray(0x40)
    for name, off in (("hud", 0x00), ("title_text", 0x20)):      # $82:C2E4, then $80:AA99 over palette 1
        r, lo, data = fi.cgram_loads(rom)[name]
        want[lo:lo + len(data)] = data
        cg.append((off, "load", name))
    if c[:0x40] != want:
        raise SystemExit("select: CGRAM bytes 0-$3F are not the HUD and title text loads")
    n = dr.set_of(rom, c)
    if n is None:
        raise SystemExit("select: BG palettes are no palette set")
    cg.append((0x40, "set", n))
    off = 0x100 + 32 * FRAME_PAL
    pid = dr.ident_pal(rom, c[off:off + 32], True)
    cg.append((off,) + pid)
    rows = dr.screen_rows(SEL_NAME, SEL_AREA, "title", rec.regs, SEL_FIELDS, pages=pages, cg=cg)
    mode = int(rec.regs["oamMode"])
    keep = [e for e in oam_entries(rec.oam, mode) if e["pal"] == FRAME_PAL]
    for i, x, y, t, a, large in dr.oam_rows(rec.oam, mode, lambda e: e["pal"] == FRAME_PAL):
        rows.append(f"oam\t{SEL_NAME}\t{i}\t{h(x, 3)}\t{h(y, 2)}\t{h(t, 2)}\t{h(a, 2)}\t{large}")
    words = sorted({w for e in keep for w in dr.entry_words(e, 0x6000)})
    for w, a, nb in dr.obj_sources(rom, v, words):
        rows.append(f"obj\t{SEL_NAME}\t{h(w)}\t{h(a, 6)}\t{nb}")
    return ["# build_select's screen (rb23_screens, d_screens format): FF2's select screen, area 24, frame 800 of "
            "the two-player recording (P1 on Carlos, P2 on Maki): the BG layers' pages, the CGRAM loads, the "
            "cursor frames' OAM entries (palette 6) and their ROM cels"] + rows


def check_select(rom):
    sys.argv = ["build_select"]
    import build_select as bs
    t = ds.Table(rs.recorded("rb23_select.tsv"))
    vram, cg, oam, regs = t.dump(rom, SEL_NAME)
    img = rs.render_layers(vram, cg, regs)
    ref = bs.load_bg(SEL_BG)
    a, b = img.load(), ref.load()
    diff = sum(1 for y in range(224) for x in range(256) if a[x, y] != b[x, y])
    q4 = sum(1 for y in range(224) for x in range(256) if bs.q4(a[x, y]) != bs.q4(b[x, y]))
    print(f"select background: {diff} of {256 * 224} pixels differ from the screenshots' splice "
          f"({q4} after the converter's 4-bit step)")
    bad = 0
    for x in (168, 88):
        got = bs.frame_image((vram, cg, oam), x)
        want = bs.frame_image(SEL, x)
        bad += sum(1 for r1, r2 in zip(got, want) for p, q in zip(r1, r2) if p != q)
    print(f"select cursor frames: {bad} pixels differ from the dump's")
    return diff == 0 and bad == 0


# ---- the intro ---------------------------------------------------------------------------------------

INTRO = ["out/ff2_intro/every1", "out/ff2_intro/every2"]
REG_FIELDS = (["blank", "bright"] + [f"bg{n}_{k}" for n in (1, 2, 3) for k in ("hs", "vs", "map", "chr", "dw", "dh")]
              + ["objmode", "objbase", "objoff", "w1l", "w1r"])
JOBS = ("bg3_font", "licence", "logo", "scene_font")
SCENE_AREA = [(5793, 31), (3735, 30), (2673, 29), (2184, 28), (930, 27), (671, 26)]   # the dump its graphics land
TEXT_LO, TEXT_HI = 0x83D000, 0x83FFFF          # bank $83's text: the story lines and the dialogue


def intro_module():
    sys.argv = ["build_intro"]
    import build_intro as bi
    return bi


def area_at(d):
    for t, a in SCENE_AREA:
        if d >= t:
            return a
    return None


def reads(bi):
    """{dump: set of what build_intro reads from it}: 'bg1', 'bg2' (tilemap, characters shown, CGRAM), 'bg3'
    (the text: tilemap, glyphs, CGRAM), 'obj' (OAM entries kept, their characters, CGRAM)"""
    out = {}
    for sc in bi.SCENES:
        for ly in sc["layers"]:
            for f in range(ly["shown"][0], ly["shown"][1] + 1):
                out.setdefault(f - 1, set()).add(f"bg{ly['bg']}")
        if sc.get("text"):
            for f in range(sc["t0"] + 1, sc["t1"] + 1):
                out.setdefault(f - 1, set()).add("bg3")
        if sc.get("flames"):
            for f in range(sc["flames"][0], sc["flames"][1] + 1):
                out.setdefault(f - 1, set()).add("obj")
    return out


def bg_view(v, regs, n):
    """(tilemap bytes, {tile byte address: bytes}) of BG n as regs show it"""
    bpp = 2 if n == 3 else 4
    m = int(regs[f"bg{n}_map"]) * 2
    size = 0x800 * (2 if regs[f"bg{n}_dw"] == "true" else 1) * (2 if regs[f"bg{n}_dh"] == "true" else 1)
    tm = bytes(v[(m + i) & 0xFFFF] for i in range(size)) if m + size > 0x10000 else v[m:m + size]
    cw = int(regs[f"bg{n}_chr"]) * 2
    tiles = {}
    for i in range(0, size, 2):
        a = (cw + ((tm[i] | tm[i + 1] << 8) & 0x3FF) * 8 * bpp) & 0xFFFF
        tiles[a] = v[a:a + 8 * bpp]
    return tm, tiles


def kept_oam(oam, mode):
    return [e for e in oam_entries(oam, mode) if -16 < e["x"] < 256 and e["y"] < 224]


def obj_view(v, oam, regs):
    mode, base, off = int(regs["objmode"]), int(regs["objbase"]), int(regs["objoff"])
    ents = kept_oam(oam, mode)
    words = sorted({w for e in ents for w in dr.entry_words(e, base, off)})
    return ([(e["i"], oam[4 * e["i"]:4 * e["i"] + 4], (oam[512 + e["i"] // 4] >> (2 * (e["i"] % 4))) & 3)
             for e in ents], {w: v[2 * w:2 * w + 32] for w in words})


class Finder:
    """the ROM sources a recording's bytes come from"""

    def __init__(self, rom):
        self.rom = rom
        self.cursor = TEXT_LO
        self.blocks = {}
        self.cg = []                       # (name, row filter, 32 bytes)

    def text(self, cs):
        """the ROM address of a run of text bytes: from the last one found on (the script is read in order),
        else anywhere in bank $83's text, else anywhere"""
        rom, seg = self.rom, bytes(cs)
        lo, hi = lorom_off(TEXT_LO), lorom_off(TEXT_HI) + 1
        for a, b in ((lorom_off(self.cursor), hi), (lo, hi), (0, len(rom))):
            i = rom.find(seg, a, b)
            if i >= 0:
                addr = 0x800000 | (i // 0x8000) << 16 | 0x8000 + i % 0x8000
                if lo <= i < hi:
                    self.cursor = addr + len(seg)
                return addr
        return None

    def grid(self, area):
        """{(cell x, cell y): word} of the area map through its page table (cells inside the map)"""
        if ("g", area) not in self.blocks:
            pt = fi.page_table(self.rom, area)
            m = fi.area_map(self.rom, area)
            g = {}
            for reg in range(256):
                if pt[reg] == 0xFFFF:
                    continue
                for cy in range(32):
                    for cx in range(32):
                        o = pt[reg] + 2 * (32 * cy + cx)
                        if o + 1 < len(m):
                            g[((reg % 32) * 32 + cx, (reg // 32) * 32 + cy)] = m[o] | m[o + 1] << 8
            self.blocks[("g", area)] = g
        return self.blocks[("g", area)]

    def block(self, area, cells):
        """(map x, y) of a block of the area map equal to cells (rows of words)"""
        key = (area, tuple(tuple(r) for r in cells))
        if key not in self.blocks:
            g = self.grid(area)
            hit = None
            for (x, y) in sorted(g, key=lambda p: (p[1], p[0])):
                if all(g.get((x + c, y + r)) == cells[r][c] for r in range(len(cells)) for c in range(len(cells[0]))):
                    hit = (8 * x, 8 * y)
                    break
            self.blocks[key] = hit
        return self.blocks[key]


def words_of(b):
    return [b[i] | b[i + 1] << 8 for i in range(0, len(b), 2)]


def tilemap_ops(fd, d, word, area, cur, got):
    """rows turning the 32 x 32 screen cur into got: a page, or blocks of the area map, or ROM rows"""
    rom = fd.rom
    if not any(got):
        return [("page", h(word), area if area is not None else 0, -1)]
    if area is not None:
        for r in range(5):
            if ds.page_words(rom, area, r) == got:
                return [("page", h(word), area, r)]
    cw, gw = words_of(cur), words_of(got)
    diff = [i for i in range(1024) if cw[i] != gw[i]]
    ops = []
    if area is not None:
        # connected runs of changed rows, each as one block over the changed columns
        rows = sorted({i // 32 for i in diff})
        groups, g = [], [rows[0]]
        for r in rows[1:]:
            if r == g[-1] + 1:
                g.append(r)
            else:
                groups.append(g)
                g = [r]
        groups.append(g)
        for g in groups:
            cs = [i % 32 for i in diff if i // 32 in g]
            c0, c1 = min(cs), max(cs)
            cells = [[gw[32 * r + c] for c in range(c0, c1 + 1)] for r in g]
            hit = fd.block(area, cells)
            if hit is None:
                return None
            ops.append(("block", h(word + 32 * g[0] + c0), area, hit[0], hit[1], c1 - c0 + 1, len(g)))
        return ops
    for r in sorted({i // 32 for i in diff}):            # no area (the CAPCOM logo): ROM rows
        cs = [i % 32 for i in diff if i // 32 == r]
        c0, c1 = min(cs), max(cs)
        seg = got[64 * r + 2 * c0:64 * r + 2 * c1 + 2]
        i = rom.find(seg, lorom_off(0x838000), lorom_off(0x83FFFF) + 1)
        if i < 0:
            return None
        ops.append(("rom", h(word + 32 * r + c0), h(0x830000 | 0x8000 + i % 0x8000, 6), len(seg)))
    return ops


def text_ops(fd, word, cur, got):
    """rows turning the BG3 tilemap cur into got: fills, and text cells from the ROM's script (a letter's top
    half with its bottom half in the row below as one 'pair' row where both changed)"""
    cw, gw = words_of(cur), words_of(got)
    diff = [i for i in range(len(gw)) if cw[i] != gw[i]]
    if not diff:
        return []
    if len(set(gw)) == 1:
        return [("fill", h(word), len(gw), h(gw[0]))]
    changed = set(diff)
    done = set()
    ops = []

    def runs_of(cols):
        out, run = [], [cols[0]]
        for c in cols[1:]:
            if c == run[-1] + 1:
                run.append(c)
            else:
                out.append((run[0], run[-1]))
                run = [c]
        out.append((run[0], run[-1]))
        return out

    def chars(r, c0, c1, half):
        ws = gw[32 * r + c0:32 * r + c1 + 1]
        attrs = {w & 0xFC00 for w in ws}
        ts = [w & 0x3FF for w in ws]
        if len(attrs) != 1:
            return None
        if half in ("top", "pair") and all(t < 0x40 for t in ts):
            cs = [t + 0x20 for t in ts]
        elif half == "bottom" and all(0x40 <= t < 0x80 for t in ts):
            cs = [t - 0x20 for t in ts]
        else:
            return None
        if half == "pair" and gw[32 * (r + 1) + c0:32 * (r + 1) + c1 + 1] != [attrs.copy().pop() | (c + 0x20) for c in cs]:
            return None
        a = fd.text(cs)
        return None if a is None else ("chars", h(word + 32 * r + c0), h(a, 6), len(ws), h(attrs.pop()), half)

    for r in sorted({i // 32 for i in diff}):
        cols = [i % 32 for i in diff if i // 32 == r and i not in done]
        if not cols:
            continue
        spans = [(min(cols), max(cols))]
        while spans:
            c0, c1 = spans.pop(0)
            ws = gw[32 * r + c0:32 * r + c1 + 1]
            if len(set(ws)) == 1 and (c1 > c0 or ws[0] & 0x3FF == 0):
                ops.append(("fill", h(word + 32 * r + c0), len(ws), h(ws[0])))
                continue
            below = r < 31 and all(32 * (r + 1) + c in changed for c in range(c0, c1 + 1) if 32 * r + c in changed)
            op = (chars(r, c0, c1, "pair") if below else None) or chars(r, c0, c1, "top") or chars(r, c0, c1, "bottom")
            if op is not None:
                ops.append(op)
                if op[-1] == "pair":
                    done.update(32 * (r + 1) + c for c in range(c0, c1 + 1))
                continue
            if c0 == c1:
                return None
            sub = runs_of([c for c in cols if c0 <= c <= c1])
            if len(sub) == 1:
                m = (c0 + c1) // 2
                sub = [(c0, m), (m + 1, c1)]
            spans = sub + spans
    return ops


def cg_candidates(rom, row, area):
    """(source fields, 32 bytes) a CGRAM row can come from, the likeliest first"""
    out = []
    own = area + 33 if area is not None else None             # the scene's palette set ($80:CF4B)
    sets = []
    for n in range(0x3540 // 192):
        try:
            sets.append((n, fi.palette_set(rom, n)))
        except ValueError:
            pass
    if 2 <= row <= 7:
        sets.sort(key=lambda s: s[0] != own)
        for n, data in sets:
            out.append((("setrow", n, row - 2), data[32 * (row - 2):32 * (row - 2) + 32]))
        for n, data in sets:
            for k in range(6):
                if k != row - 2:
                    out.append((("setrow", n, k), data[32 * k:32 * k + 32]))
    pids = [(("pid", pid), fi.palette(rom, pid)) for pid in range(0x80)]
    out = (pids + out) if row >= 8 else (out + pids)            # OBJ rows: the sprite palettes ($80:8102)
    for name, (r, lo, data) in fi.cgram_loads(rom).items():
        if lo <= 32 * row < lo + len(data):
            o = 32 * row - lo
            out.append((("load", name), data[o:o + 32]))
    for k in range(16):
        a = 0x7FE480 + 32 * k
        out.append((("w7f", h(a, 6), 32), fi.window_7f(rom, a, 32)))
    if not 2 <= row <= 7:
        for n, data in sets:
            for k in range(6):
                out.append((("setrow", n, k), data[32 * k:32 * k + 32]))
    return out


_cg_index = {}


def cg_index(rom, row, area):
    """{32 bytes: source fields} for a CGRAM row: every candidate at every fade step, the likeliest candidate
    first"""
    key = (row, area)
    if key not in _cg_index:
        idx = {}
        idx.setdefault(bytes((rs.BOOT_FILL & 255, rs.BOOT_FILL >> 8)) * 16, ("fill", h(rs.BOOT_FILL), 32))
        idx.setdefault(bytes(32), ("fill", h(0), 32))
        cands = cg_candidates(rom, row, area)
        for src, data in cands:                                  # the likeliest source at its least fade
            for f in range(32):
                idx.setdefault(fi.fade(bytes(data), f) if f else bytes(data), src + (("fade", f) if f else ()))
        if 2 <= row <= 7:                                        # B's photo turning sepia ($80:ABC9)
            for level in range(1, 256):
                idx.setdefault(rs.blend(rom, 60, 65, level)[32 * (row - 2):32 * (row - 2) + 32], ("blend", 60, 65, level))
        _cg_index[key] = (idx, cands)
    return _cg_index[key]


def cg_row(rom, row, area, cur, got):
    """a cg row's fields turning CGRAM row cur into got"""
    idx, cands = cg_index(rom, row, area)
    if got in idx:
        return idx[got]
    for src, data in cands:                                      # a write caught part way
        for f in range(32):
            d = fi.fade(bytes(data), f) if f else bytes(data)
            for c in range(1, 16):
                if d[:2 * c] == got[:2 * c] and cur[2 * c:] == got[2 * c:]:
                    return src + (("fade", f) if f else ()) + ("upto", c)
                if cur[:2 * c] == got[:2 * c] and d[2 * c:] == got[2 * c:]:
                    return src + (("fade", f) if f else ()) + ("from", c)
    return None


def make_intro(rom):
    bi = intro_module()
    cap = bi.Capture(INTRO)
    rd = reads(bi)
    fd = Finder(rom)
    rows = ["# build_intro's timeline (rb23_screens): FF2's CAPCOM logo and story, frames 368-6611 from power-on "
            "with no input; the registers it reads, window 1 at line 112, and the memory changes per dump frame "
            "(the loads, the map pages and block copies, the text cells' ROM addresses, the CGRAM sources and "
            "steps, the eye flames' OAM entries and ROM cels)"]
    last = {}
    for f in range(bi.T0, bi.T_END + 1):
        r = cap.regs[f]
        for k in REG_FIELDS:
            if last.get(k) != r[k]:
                rows.append(f"reg\t{f}\t{k}\t{r[k]}")
                last[k] = r[k]
    lastw = 0
    for sc in bi.SCENES:
        for ly in sc["layers"]:
            if ly.get("circle"):
                for f in range(ly["shown"][0], ly["shown"][1] + 1):
                    w = cap.window1(f)
                    w = None if w is None else w[rs.CIRCLE_LINE]
                    if w != lastw:
                        rows.append(f"win\t{f}\t-\t-" if w is None else f"win\t{f}\t{w[0]}\t{w[1]}")
                        lastw = w
    # the memory timeline: a model of the dumps, fixed where it differs on what build_intro reads
    first, final = bi.T0 - 1, bi.T_END - 1
    vram, cg, oam = bytearray(0x10000), bytearray(512), bytearray(544)
    rs.park(oam)
    unexplained = []
    held = []
    prev = None

    def apply(d, ops):
        rs.apply_rows(rom, [(k, [str(x) for x in a]) for k, *a in ops], vram, cg, oam)
        for k, *a in ops:
            rows.append("\t".join([k, str(d)] + [str(x) for x in a]))

    for d in range(first, final + 1):
        v, c, o = cap.dump(d)
        regs = cap.regs.get(d + 1, cap.regs[bi.T0])
        area = area_at(d)
        ops = []
        if d == first:
            ops += [("job", "bg3_font"), ("job", "licence")]
        # character loads: a job whose bytes the dump now holds and the last dump did not
        if prev is not None and v[:0x9800] != prev[:0x9800]:
            for name in ([("area", area)] if area is not None else []) + [(j,) for j in JOBS]:
                word, data, mask, _ = fi.vram_job(rom, name[0], name[1] if len(name) > 1 else None)
                b = 2 * word
                seg = v[b:b + len(data)]
                if all(seg[i] == data[i] for i in range(len(data)) if mask[i]) and \
                        any(prev[b + i] != data[i] for i in range(len(data)) if mask[i]) and \
                        any(vram[b + i] != data[i] for i in range(len(data)) if mask[i]):
                    ops.append(("job",) + tuple(str(x) for x in name))
        if ops:
            apply(d, ops)
            ops = []
        # tilemaps
        for word in (0x5000, 0x5400, 0x5800, 0x5C00):
            got, cur = v[2 * word:2 * word + 0x800], bytes(vram[2 * word:2 * word + 0x800])
            if got != cur:
                t = tilemap_ops(fd, d, word, area, cur, got)
                if t is None:
                    unexplained.append((d, f"tilemap {word:#x}"))
                else:
                    apply(d, t)
        got, cur = v[0x9800:0xA000], bytes(vram[0x9800:0xA000])
        if got != cur:
            t = text_ops(fd, 0x4C00, cur, got)
            if t is None:
                unexplained.append((d, "text"))
            else:
                apply(d, t)
        # CGRAM rows
        for row in range(16):
            got, cur = c[32 * row:32 * row + 32], bytes(cg[32 * row:32 * row + 32])
            if got != cur:
                src = cg_row(rom, row, area, cur, got)
                if src is None:
                    unexplained.append((d, f"cgram row {row}"))
                else:
                    apply(d, [("cg", h(32 * row, 2)) + tuple(src)])
        # the eye flames: OAM entries and their characters
        if "obj" in rd.get(d, ()):
            mode = int(regs["objmode"])
            want_e, want_t = obj_view(v, o, regs)
            have_e, have_t = obj_view(bytes(vram), bytes(oam), regs)
            noise = [w for w in want_t if want_t[w] != have_t.get(w) and not dr_find(rom, want_t[w])]
            if noise:
                # OAM already names cels the uploader sends a frame later: those words still hold the
                # recording's power-on VRAM, not ROM data; the entries before are kept for this frame
                held.append((d, len(noise)))
                prev = v
                continue
            if want_e != have_e:
                ops = [("oamoff",)]
                for i, x, y, t, a, large in dr.oam_rows(o, mode, lambda e: -16 < e["x"] < 256 and e["y"] < 224):
                    ops.append(("oam", i, h(x, 3), h(y, 2), h(t, 2), h(a, 2), large))
                apply(d, ops)
                have_e, have_t = obj_view(bytes(vram), bytes(oam), regs)
            bad = [w for w in want_t if want_t[w] != have_t.get(w)]
            if bad:
                apply(d, [("obj", h(w), h(a, 6), n) for w, a, n in dr.obj_sources(rom, v, bad)])
        prev = v
    for d, what in unexplained:
        print(f"intro: dump {d}: {what} not explained ({'read' if d in rd else 'not read'})")
    for d, n in held:
        print(f"intro: dump {d}: {n} OBJ characters the entries name are power-on VRAM (uploaded a frame "
              f"later): the entries of dump {d - 1} kept")
    rows.insert(1, f"last\t{bi.T_END}")
    return rows


def dr_find(rom, seg):
    """seg is ROM bytes (a cel's 32-byte character, anywhere in the ROM)"""
    return rom.find(bytes(seg)) >= 0


def check_intro(rom):
    bi = intro_module()
    cap = bi.Capture(INTRO)
    src = rs.IntroSource(rom, rs.recorded("rb23_intro.tsv"))
    rd = reads(bi)
    bad = {}
    n = 0
    for f in range(bi.T0, bi.T_END + 1):
        for k in REG_FIELDS:
            if src.regs[f][k] != cap.regs[f][k]:
                bad.setdefault("regs", []).append((f, k))
    for sc in bi.SCENES:
        for ly in sc["layers"]:
            if ly.get("circle"):
                for f in range(ly["shown"][0], ly["shown"][1] + 1):
                    w = cap.window1(f)
                    g = src.window1(f)
                    if (w is None) != (g is None) or (w is not None and w[rs.CIRCLE_LINE] != g[rs.CIRCLE_LINE]):
                        bad.setdefault("window", []).append(f)
    for d in sorted(rd):
        v, c, o = cap.dump(d)
        gv, gc, go = src.dump(d)
        regs = cap.regs[d + 1]
        for what in sorted(rd[d]):
            n += 1
            if what.startswith("bg"):
                k = int(what[2])
                if bg_view(v, regs, k) != bg_view(gv, regs, k):
                    bad.setdefault(what, []).append(d)
            else:
                want, got = obj_view(v, o, regs), obj_view(gv, go, regs)
                if want != got:
                    noise = [w for w, t in want[1].items() if not dr_find(rom, t)]
                    bad.setdefault("obj, power-on VRAM held (not a failure)" if noise else what, []).append(d)
        if c != gc:
            bad.setdefault("cgram", []).append(d)
    print(f"intro: {bi.T_END - bi.T0 + 1} frames of registers, {len(rd)} dumps read ({n} layer reads); "
          + ("all equal" if not bad else "; ".join(f"{k}: {len(v)} differ, first {v[:3]}" for k, v in bad.items())))
    return all(k.startswith("obj, power-on") for k in bad)


TABLES = {"select": ("rb23_select.tsv", make_select, check_select),
          "intro": ("rb23_intro.tsv", make_intro, check_intro)}


def main():
    cmd, rom_path = sys.argv[1], sys.argv[2]
    which = sys.argv[3:] or list(TABLES)
    os.chdir(ROOT)
    rom = fi.load_rom(rom_path)
    ok = True
    for k in which:
        name, make, check = TABLES[k]
        if cmd == "make":
            rows = make(rom)
            open(rs.recorded(name), "w").write("\n".join(rows) + "\n")
            print(f"{name}: {len(rows)} rows")
        else:
            ok &= check(rom)
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
