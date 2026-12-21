"""Write and check tools/rombuild/recorded/a_stage.tsv (grp_a_stage.py has the format): the recorded moments the
stage-background converters read, as numbers, checked against the recordings they came from. Development only
(reads captures); the converters' ROM modes read the table and ff2.sfc.

usage: python3 -I grp_a_tables.py make  <ff2.sfc> <table> [--root <dir holding captures/ and out/>]
       python3 -I grp_a_tables.py check <ff2.sfc> <table> [--root ...]

The moments:
  stage 1, work RAM   the README's W0-W2 (rec2 objects60 s2p_502 first, s2p_508 f51060, s2p_516 f99120):
                      area, camera, mode, the word after the cells (build_sandbox_assets --areas, render_area_map)
  stage 1, video      stage1_full f03400, stage1_video seg8 f51064 / seg16 f99120 (VRAM, CGRAM): the CGRAM rows
                      (BG rows the maps draw, sprite rows 8-15) (build_sandbox_assets --video / --cgram,
                      render_area_map)
  later areas         each area's map dump of out/stage_budget/inventory.json (measure_stages' 'play' dump):
                      area, camera, mode, the word after the cells, the kept block copies made before it
                      (captures/stages_2p/seg*/bgcopy.tsv, frames up to the dump's), the CGRAM rows the map
                      draws, area 10's band; and its colour states (maps/area<NN>/states.pickle) as a<NN>.s<i>:
                      the CGRAM rows the map draws (none for the areas whose states build_later_areas replaces
                      with the palette copies, PCYCLE: their count only)

A row's source is the first of grp_a_stage.sources(row) equal to all 32 bytes, else (BG rows) the first equal on
the colours the map draws (named in a comment). check rebuilds each moment from the ROM and the table
(grp_a_stage.wram / vram / cgram) and compares it with the recording on everything the converters read: the
camera words, $AB5E, the page table, the cells and the word after them, bank $7F over every page the page table
names inside the map, the boot blocks; the characters of every tile the map draws; area 10's band rows; per
CGRAM row, the colours the map draws (BG rows) or colours 1-15 (sprite rows); the colour states' count; the later
dumps' BG1 / BG2 character bases (0: build_later_areas.PLAY_CHR). It names the pages the page table gives past a
map's end (area 6: $1800, the graphics' bytes as map words), which it does not cover.
"""
import glob
import json
import os
import pickle
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "convert"))
import ff2_image as fi  # noqa: E402
import grp_a_stage as gs  # noqa: E402
from snes_ppu import decode_tile  # noqa: E402

STAGE1_W = [("s2p_502", None), ("s2p_508", "captures/rec2/objects60/s2p_508/wram_051060.bin"),
            ("s2p_516", "captures/rec2/objects60/s2p_516/wram_099120.bin")]
STAGE1_V = ["captures/stage1_full/f03400", "captures/stage1_video/seg8/video/f51064",
            "captures/stage1_video/seg16/video/f99120"]
BAND = (10,)                      # build_later_areas SPEC's band areas (BG1's tilemap from the dump's .ppu)
BAND_REG = {}


def w16(b, a):
    return b[a] | b[a + 1] << 8


def stage1_wram_paths(root):
    out = []
    for name, p in STAGE1_W:
        if p is None:
            p = sorted(glob.glob(os.path.join(root, "captures/rec2/objects60/s2p_502/wram_*.bin")))[0]
            p = os.path.relpath(p, root)
        out.append(p)
    return out


def wram_name(path):
    return "%s.%s" % (os.path.basename(os.path.dirname(path)), os.path.splitext(os.path.basename(path))[0])


def map_pages(rom, area):
    """(the pages the page table names inside the map, those past the map's end)"""
    m = len(fi.area_map(rom, area))
    ps = {p for p in fi.page_table(rom, area) if p != 0xFFFF}
    return sorted(p for p in ps if p + 0x800 <= m), sorted(p for p in ps if p + 0x800 > m)


def page_words(rom, area, kept=()):
    """every map word of every page the page table names inside the map"""
    bank = gs.bank_7f(rom, area, kept)
    return {bank[p + 2 * i] | bank[p + 2 * i + 1] << 8 for p in map_pages(rom, area)[0] for i in range(1024)}


def used_colours(rom, area, kept=(), vram=None):
    """{row: set of colours 1-15} the words of every page draw (characters at word 0 of vram, default the
    area's graphics)."""
    v = vram if vram is not None else fi.area_gfx(rom, area) + bytes(0x10000)
    cache, used = {}, {}
    for e in page_words(rom, area, kept):
        t, pn = e & 0x3FF, (e >> 10) & 7
        if t not in cache:
            cache[t] = {x for row in decode_tile(v, t * 32, 4) for x in row if x}
        used.setdefault(pn, set()).update(cache[t])
    return used


def identify(rom, row, got, used):
    """(source, note) for a CGRAM row: whole-row match first, else on the used colours (BG rows)."""
    srcs = gs.sources(rom, row)
    if row >= 8:
        hit = next((s for s, d in srcs if d[2:] == got[2:]), None)
        return hit, "colours 1-15"
    hit = next((s for s, d in srcs if d == got), None)
    if hit:
        return hit, None
    hit = next((s for s, d in srcs if all(d[2 * i:2 * i + 2] == got[2 * i:2 * i + 2] for i in used)), None)
    return hit, ("on the colours the map draws %s" % sorted(used)) if hit else None


def chain_copies(root):
    """[(frame, area, (sx, sy, dx, dy, w, r, keep, layer word))] from captures/stages_2p's bgcopy.tsv"""
    out = set()
    for p in glob.glob(os.path.join(root, "captures/stages_2p/seg*/bgcopy.tsv")):
        for line in open(p):
            f = line.split()
            if len(f) >= 11 and f[0] == "bgcopy":
                v = [int(x) for x in f[1:12]]
                out.add((v[9], v[0], tuple(v[1:9])))
    return sorted(out)


def moments(root):
    """[(name, kind, area, wram path, vram path, cgram path, frame, states pickle)] in table order"""
    out = []
    for a, p in enumerate(stage1_wram_paths(root)):
        out.append((wram_name(p), "s1w", a, p, None, None, None, None))
    for a, b in enumerate(STAGE1_V):
        out.append((os.path.basename(b), "s1v", a, None, b + ".vram", b + ".cgram", None, None))
    inv = json.load(open(os.path.join(root, "out/stage_budget/inventory.json")))
    for k in sorted(inv, key=int):
        x = inv[k]
        if x.get("missing"):
            continue
        a, b = int(k), x["dump"]
        out.append((os.path.basename(b), "later", a, b + ".wram", b + ".vram", b + ".cgram", x["frame"],
                    os.path.join(root, "out/stage_budget/maps/area%02d/states.pickle" % a)))
    return out


def pcycle_areas():
    import build_later_areas as bla
    return set(bla.PCYCLE)


def band_x0(rom, a, kept, v, cam_x):
    """the first map column of the 64 BG1's tilemap rows 0-16 hold: cam_x >> 3 when it explains the dump,
    else the nearest that does"""
    for x0 in sorted(range(max(0, (cam_x >> 3) - 64), (cam_x >> 3) + 65), key=lambda x: abs(x - (cam_x >> 3))):
        img = gs.vram(rom, dict(area=a, kept=kept, band=BAND_REG[a] + (x0,)))
        if all(img[o] == v[o] for o in band_bytes(BAND_REG[a][0])):
            return x0
    raise SystemExit("area %d: no map window explains the band rows" % a)


def ppu_bg0(base):
    """(tilemap word, chr word, 1 if 64 wide) of BG1 in a dump's .ppu"""
    for line in open(base + ".ppu"):
        f = line.split()
        if f and f[0] == "bg0":
            r = {f[i]: f[i + 1] for i in range(1, len(f) - 1, 2)}
            return int(r["map"]), int(r["chr"]), 1 if r["dw"] == "true" else 0
    raise SystemExit(base + ".ppu: no bg0 line")


def band_bytes(tmap):
    return [((tmap + (tx // 32) * 0x400 + ty * 32 + (tx % 32)) * 2 + j) & 0xFFFF
            for tx in range(64) for ty in range(gs.BAND_ROWS) for j in (0, 1)]


def make(rom, table, root):
    copies = chain_copies(root)
    pcyc = pcycle_areas()
    rows = ["# the stage backgrounds' recorded moments (tools/rombuild/grp_a_stage.py has the format; written and checked",
            "# by tools/rombuild/grp_a_tables.py from the recordings): camera values, kept block copies and which palette",
            "# set / cycle state / pick / sprite id each CGRAM row held"]
    for name, kind, a, wp, vp, cp, fr, stp in moments(root):
        rows.append("area\t%s\t%d" % (name, a))
        kept = []
        if wp:
            w = open(os.path.join(root, wp), "rb").read()
            n = len(fi.area_cells(rom, a))
            rows.append("cam\t%s\t%d\t%d\t%d\t%d\t%d\t%d" % (name, w16(w, 0xAB3D), w16(w, 0xAB41), w16(w, 0xAB45),
                                                         w16(w, 0xAB49), w[0xAB5E], w16(w, 0xE000 + n)))
        if fr is not None:
            kept = [c[:6] for f, ar, c in copies if ar == a and f <= fr and c[6]]
            rows += ["kept\t%s\t%s" % (name, "\t".join(str(v) for v in c)) for c in kept]
        if kind == "later":
            v = open(os.path.join(root, vp), "rb").read()
            if a in BAND:
                tm, ch, dw = ppu_bg0(os.path.join(root, os.path.splitext(vp)[0]))
                BAND_REG[a] = (tm, ch, dw)
                rows.append("band\t%s\t%d\t%d\t%d\t%d" % (name, tm, ch, dw, band_x0(rom, a, kept, v, w16(w, 0xAB3D))))
        cgs = []
        if cp:
            cgs.append((name, open(os.path.join(root, cp), "rb").read(), kind == "s1v"))
        if stp:
            sts = pickle.load(open(stp, "rb"))
            for i, (cx, cy, b) in enumerate(sts):
                sname = "a%02d.s%d" % (a, i)
                if sname != name:
                    rows.append("area\t%s\t%d" % (sname, a))
                if a in pcyc and i > 0:
                    rows.append("# %s: build_later_areas replaces this state's colours (PCYCLE): count only" % sname)
                    continue
                cgs.append((sname, b, False))
        used = used_colours(rom, a, kept)
        for cname, c, sprites in cgs:
            for row in list(range(8)) + (list(range(8, 16)) if sprites else []):
                got = c[32 * row:32 * row + 32]
                src, note = identify(rom, row, got, used.get(row, set()))
                if src is None:
                    if row < 8 and used.get(row):
                        raise SystemExit("%s row %d: no source on the colours the map draws" % (cname, row))
                    continue
                if row < 8 and not used.get(row) and note:
                    continue
                rows.append("pal\t%s\t%d\t%s\t%d" % (cname, row, src[0], src[1]) + ("\t%d" % src[2] if src[0] == "pick" else "")
                            + ("\t# %s" % note if note and row < 8 else ""))
    open(table, "w").write("\n".join(rows) + "\n")
    print("%s: %d rows" % (table, len(rows)))


def check(rom, table, root):
    T = gs.load(table)
    pcyc = pcycle_areas()
    bad = []
    n_cmp = 0
    for name, kind, a, wp, vp, cp, fr, stp in moments(root):
        mo = T.get(name)
        if mo is None or mo["area"] != a:
            bad.append("%s: missing or wrong area" % name)
            continue
        used = used_colours(rom, a, mo["kept"], gs.vram(rom, mo))
        if wp:
            w = open(os.path.join(root, wp), "rb").read()
            img = gs.wram(rom, mo)
            m = fi.area_map(rom, a)
            pt = fi.page_table(rom, a)
            end = max([p + 0x800 for p in pt if p != 0xFFFF] + [len(m)])
            n = len(fi.area_cells(rom, a))
            tbl = w[0xD62D:0xD62D + 256]
            blocks = [tbl[i] for i in range(0, 256, 2) if tbl[i] != 0xFF]
            nn = (max(blocks) + 1) * 0x200 if blocks else 0
            regions = [(0xAB3D, 2), (0xAB41, 2), (0xAB45, 2), (0xAB49, 2), (0xAB5E, 1), (0xAB67, 512),
                       (0xE000, n + 2), (0x10000, end), (0x18000, len(fi.boot_7f8000(rom))),
                       (0x1C000, len(fi.boot_7fc000(rom)))]
            if nn != n:
                bad.append("%s: the block table gives %d cell bytes, the ROM's cells %d" % (name, nn, n))
            for lo, size in regions:
                n_cmp += size
                if w[lo:lo + size] != img[lo:lo + size]:
                    k = next(i for i in range(size) if w[lo + i] != img[lo + i])
                    bad.append("%s: work RAM $%05X+%X differs at +$%X" % (name, lo, size, k))
        if vp:
            v = open(os.path.join(root, vp), "rb").read()
            img = gs.vram(rom, mo)
            for t in sorted({e & 0x3FF for e in page_words(rom, a, mo["kept"])}):
                n_cmp += 32
                if v[t * 32:t * 32 + 32] != img[t * 32:t * 32 + 32]:
                    bad.append("%s: VRAM character %d differs" % (name, t))
            if mo.get("band"):
                ob = band_bytes(mo["band"][0])
                n_cmp += len(ob)
                if any(v[o] != img[o] for o in ob):
                    bad.append("%s: band rows differ" % name)
        if kind == "later":                           # build_later_areas' PLAY_CHR: BG1 / BG2 characters at 0
            ppu = open(os.path.join(root, os.path.splitext(vp)[0] + ".ppu")).read()
            chrs = [int(c) for c in re.findall(r"^bg[01] chr (\d+)", ppu, re.M)]
            if chrs != [0, 0]:
                bad.append("%s: BG1 / BG2 character bases %s, not 0" % (name, chrs))
        cgs = []
        if cp:
            cgs.append((name, open(os.path.join(root, cp), "rb").read(), kind == "s1v"))
        if stp:
            sts = pickle.load(open(stp, "rb"))
            got_n = len([k for k in T if k.startswith("a%02d.s" % a)])
            if got_n != len(sts):
                bad.append("area %d: %d colour states in the table, %d recorded" % (a, got_n, len(sts)))
            for i, (cx, cy, b) in enumerate(sts):
                if not (a in pcyc and i > 0):
                    cgs.append(("a%02d.s%d" % (a, i), b, False))
        for cname, c, sprites in cgs:
            img = gs.cgram(rom, T[cname])
            for row in list(range(8)) + (list(range(8, 16)) if sprites else []):
                cols = sorted(used.get(row, ())) if row < 8 else range(1, 16)
                for i in cols:
                    n_cmp += 2
                    if c[32 * row + 2 * i:32 * row + 2 * i + 2] != img[32 * row + 2 * i:32 * row + 2 * i + 2]:
                        bad.append("%s: CGRAM row %d colour %d differs" % (cname, row, i))
                        break
    print("%s: %d moments, %d bytes compared, %d differences" % (table, len(T), n_cmp, len(bad)))
    past = {a: map_pages(rom, a)[1] for a in range(fi.AREAS) if any(m[2] == a for m in moments(root)) and map_pages(rom, a)[1]}
    print("not covered (pages the page table names past the map's end: the graphics' bytes as map words): " +
          ", ".join("area %d $%s" % (a, "/$".join("%04X" % p for p in ps)) for a, ps in past.items()))
    for b in bad[:40]:
        print("  " + b)
    if bad:
        raise SystemExit(1)


def main():
    args = sys.argv[1:]
    root = args[args.index("--root") + 1] if "--root" in args else os.path.normpath(os.path.join(HERE, "..", ".."))
    rom = fi.load_rom(args[1])
    os.chdir(root)
    (make if args[0] == "make" else check)(rom, args[2], ".")


if __name__ == "__main__":
    main()
