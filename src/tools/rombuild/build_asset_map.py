"""Asset map: every block FF2's unpacker can load, the DMA jobs that move them, the bank-$7F windows
the converters read, and (when given) the DMA rows of recorded runs (development tool, not shipped).

usage: python3 -I build_asset_map.py <ff2.sfc> <out.tsv> [--verify verify_dumps.tsv]
                                     [--dma <dma.tsv>...] [--raw <asset_map_raw.tsv>...]
Columns: kind, source, destination, size, packed, caller, areas, evidence.
Evidence: "table" = read from FF2's own pointer tables the way its code reads them;
"dumps N/M" = unpacked bytes equal Mesen memory in N of M dumps (verify_dumps.py);
"recording <file>" = seen in a recorded run's DMA log; "replay" = asset_map.lua (fold_raw: the replay
rows are folded over all the given segments; see fold_raw for their kinds).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ff2_tables import (AREAS, FIXED, cell_src, gfx_list, load_rom, map_src, pack_src,  # noqa: E402
                        unpack)
from ff2_unpack import lorom_off  # noqa: E402

AREA_NAMES = {0x17: "ending entry", 0x18: "ending last picture", 0x19: "continue screen"}
for _a in range(0x1A, 0x25):
    AREA_NAMES[_a] = "ending scene"


def fa(a):
    return "$%02X:%04X" % (a >> 16, a & 0xFFFF)


def area_label(areas):
    return ",".join("%d" % a for a in sorted(areas))

def region(a):
    """What a 24-bit LoROM CPU address is: rom, wram (with its $7E/$7F address) or other."""
    bank, off = a >> 16, a & 0xFFFF
    if bank in (0x7E, 0x7F):
        return "wram", a
    if (bank & 0x7F) < 0x40:
        if off < 0x2000:
            return "wram", 0x7E0000 | off
        return ("rom", a) if off >= 0x8000 else ("other", a)
    if bank >= 0xC0 or off >= 0x8000:
        return "rom", a
    return "other", a


def target(t):
    k, _, v = t.partition(":")
    if k == "vram":
        return "VRAM word " + v
    if k == "cgram":
        return "CGRAM " + v
    if k == "wram":
        return "WRAM " + fa(0x7E0000 + int(v, 16))
    return {"oam": "OAM"}.get(k, t)


def runs(pages):
    """256-byte pages -> '$7F:0000-$7F:3FFF, ...'"""
    out, start, prev = [], None, None
    for p in sorted(pages) + [None]:
        if start is not None and (p is None or p != prev + 0x100):
            out.append("%s-%s" % (fa(start), fa(prev + 0xFF)))
            start = None
        if p is not None and start is None:
            start = p
        prev = p
    return ", ".join(out)


def seg_name(path):
    return os.path.basename(os.path.dirname(os.path.abspath(path)))


def seg_order(name):
    """The asset map replay's segment folders in game order: sega0 (the attract), segb<i> (power-on to stage 1's
    end), seg<i> (stage 2 to the ending)"""
    for k, pre in enumerate(("sega", "segb", "seg")):
        if name.startswith(pre) and name[len(pre):].isdigit():
            return (k, int(name[len(pre):]))
    return (3, 0, name)


def replay_areas(areas):
    """$ADC6 values above the last area (36) are FF2's work RAM before its init (power-on)"""
    return ",".join(x for x in (area_label(a for a in areas if a <= 36),
                                "boot" if any(a > 36 for a in areas) else "") if x)


def fold_raw(paths, static_src, intro):
    """asset_map.lua logs (asset_map_raw.tsv per replay segment) folded over all segments:
    unpack_new   an unpacker call whose source is no static block (a gap in the static map)
    dma_rom      general DMA from ROM, one row per (source, size, target kind), the target addresses as a range
    dma_wram     general DMA from work RAM, the same way
    dma_rom_span the dma_rom sources merged into contiguous ROM ranges per target kind
    wram_write   CPU writes into $7F:0000-$7F:FFFF / $7E:E000-$7E:FFFF, one row per writer PC (and inside /
                 outside an unpacker call), the pages as address ranges
    unpack_seen  per static block kind: how many replay calls and which areas (evidence for the static rows)
    Columns as the static rows; "caller" is the PC Mesen reports in the write callback: the address after the
    store to $420B (D rows) or after the writing instruction (W rows; $00:0010 is the unpacker's MVN at $00:000D).
    A DMA whose VRAM address another channel sets (the cel uploader's STA $00420B at $80:88E4 / $80:8942:
    channel 2 writes $2116 between channels 1 and 3) shows the address the CPU last wrote."""
    unp, dmas, wrs, seen = {}, {}, {}, {}
    for r in sorted(paths, key=lambda p: seg_order(seg_name(p))):
        sg = seg_name(r)
        for line in open(r):
            f = line.rstrip("\n").split("\t")
            if f[0] == "U":
                fr, area, caller, src, dst, size = int(f[1]), int(f[2]), f[3], int(f[4], 16), f[5], f[7]
                if src in static_src:
                    e = seen.setdefault(static_src[src], [0, set()])
                    e[0] += 1
                    e[1].add(area)
                else:
                    if size == "0":   # the areas with no collision cells: an empty block
                        e = seen.setdefault("cells (empty block)", [0, set()])
                        e[0] += 1
                        e[1].add(area)
                        continue
                    e = unp.setdefault((src, dst, size), [fr, sg, set(), set(), 0])
                    e[2].add(area); e[3].add(caller); e[4] += 1
            elif f[0] == "D":
                fr, last, area, pc, n = int(f[1]), int(f[2]), int(f[3]), f[4], int(f[5])
                src, size, tgt = int(f[8], 16), f[9], target(f[10])
                kind, a = region(src)
                if kind == "other":
                    continue
                tk, _, tv = tgt.rpartition(" ") if " " in tgt else (tgt, "", "")
                e = dmas.setdefault(("dma_" + kind, a, size, tk), [fr, last, sg, set(), set(), 0, set(), set()])
                e[1] = max(e[1], last); e[3].add(area); e[4].add(pc); e[5] += n; e[6].add(sg); e[7].add(tv)
            elif f[0] == "W":
                fr, last, area, pc, page, inu, nb = (int(f[1]), int(f[2]), int(f[3]), f[4], int(f[5], 16),
                                                     f[6], int(f[7]))
                e = wrs.setdefault((pc, inu), [fr, last, sg, set(), set(), 0, set()])
                e[1] = max(e[1], last); e[3].add(area); e[4].add(page); e[5] += nb; e[6].add(sg)
    rows = []
    for (src, dst, size), (fr, sg, areas, callers, n) in sorted(unp.items()):
        rows.append("\t".join(["unpack_new", fa(src), "$" + dst, size, "-", ",".join(sorted(callers)),
                               replay_areas(areas), "replay: %d calls, first %s frame %d" % (n, sg, fr)]))
    for (kind, a, size, tk), (fr, last, sg, areas, pcs, n, sgs, tvs) in sorted(dmas.items()):
        also = "; also in the intro recording" if (fa(a), size) in intro else ""
        tv = sorted(tvs)
        tgt = ("%s %s" % (tk, tv[0])).strip() if len(tv) == 1 else "%s %s-%s (%d addresses)" % (tk, tv[0], tv[-1],
                                                                                                 len(tv))
        rows.append("\t".join([kind, fa(a), tgt, size, "-", ",".join("$" + p for p in sorted(pcs)),
                               replay_areas(areas), "replay: %d times in %d segments, first %s frame %d%s" %
                               (n, len(sgs), sg, fr, also)]))
    # the ROM bytes general DMA reads raw, merged into contiguous ranges per target kind
    spans = {}
    for (kind, a, size, tk) in dmas:
        if kind == "dma_rom":
            spans.setdefault(tk, []).append((a, a + int(size)))
    for tk, iv in sorted(spans.items()):
        iv.sort()
        merged = []
        for lo, hi in iv:
            if merged and lo <= merged[-1][1]:
                merged[-1][1] = max(merged[-1][1], hi)
            else:
                merged.append([lo, hi])
        for lo, hi in merged:
            rows.append("\t".join(["dma_rom_span", fa(lo), tk.replace(" word", ""), str(hi - lo), "-", "-", "-",
                                   "replay: ROM bytes read raw by general DMA"]))
    for (pc, inu), (fr, last, sg, areas, pages, nb, sgs) in sorted(wrs.items()):
        rows.append("\t".join(["wram_write", "$" + pc, runs(pages), str(nb), "-",
                               "in an unpacker call" if inu == "1" else "-", replay_areas(areas),
                               "replay: %d segments, first %s frame %d" % (len(sgs), sg, fr)]))
    for name, (n, areas) in sorted(seen.items()):
        rows.append("\t".join(["unpack_seen", name, "-", "-", "-", "-", replay_areas(areas),
                               "replay: %d calls" % n]))
    return rows


def main():
    rom = load_rom(sys.argv[1])
    args = sys.argv[3:]
    opt = {}
    key = None
    for a in args:
        if a.startswith("--"):
            key = a
            opt.setdefault(key, [])
        else:
            opt[key].append(a)
    proof = {}
    for v in opt.get("--verify", []):
        for line in open(v):
            if line.startswith("#") and not line.startswith("#kind"):
                k, s, e, t = line[1:].rstrip("\n").split("\t")
                proof[(k, s)] = "dumps %s/%s" % (e, t)
    rows = ["kind\tsource\tdestination\tsize\tpacked\tcaller\tareas\tevidence"]

    def blk(kind, src, dst, caller, areas, pkind):
        data, st = unpack(rom, src, True)
        rows.append("\t".join([kind, fa(src), dst, str(len(data)), str(st["packed"]), caller, areas,
                               "table; " + proof.get((pkind, fa(src)), "no dump")]))

    packs = {}
    for a in range(AREAS):
        for i, k in enumerate(gfx_list(rom, a)):
            packs.setdefault(k, set()).add(a)
    for k in sorted(packs):
        blk("gfx_pack_%02x" % k, pack_src(rom, k), "$7F:0020.. (list order) -> VRAM", "$80:A56F", area_label(packs[k]), "gfx")
    maps, cells = {}, {}
    for a in range(AREAS):
        maps.setdefault(map_src(rom, a), set()).add(a)
        if unpack(rom, cell_src(rom, a)):
            cells.setdefault(cell_src(rom, a), set()).add(a)
    for s, ar in sorted(maps.items()):
        blk("map", s, "$7F:0000", "$80:A5F7", area_label(ar), "map")
    for s, ar in sorted(cells.items()):
        blk("cells", s, "$7E:E000", "$80:A620", area_label(ar), "cells")
    fixed_proof = {0x88BB00: "boot", 0x87F500: "boot"}
    for name, s, d, caller in FIXED:
        data, st = unpack(rom, s, True)
        ev = proof.get((fixed_proof.get(s, "-"), fa(s)), "")
        if s == 0x889800:
            ev = "all 2066 bytes in VRAM byte $4000 (stages_2p a23 dump), bank $7F modelled"
        if s == 0x88B500:
            ev = "all 1795 bytes in VRAM byte $9000 (title logo dump)"
        rows.append("\t".join([name, fa(s), "$%02X:%04X" % (d >> 16, d & 0xFFFF), str(len(data)), str(st["packed"]),
                               caller, "boot" if "boot" in name else "-", "table; " + ev]))
    # the DMA queue jobs ($246E list: source, size, VRAM word address) set next to the unpacks
    for src, size, vword, who in [("$7F:0000", "end of the packs", "$0000", "$80:A56F"),
                                  ("$7F:0000", "$4000", "$2000", "$80:A674 (2066 bytes unpacked, rest is bank $7F as left)"),
                                  ("$7F:D000", "$0800", "$4800", "$80:A649 ($80:E8FF, $82:95B8)"),
                                  ("$7F:D000", "$0800", "$3900", "$80:A6BC ($80:C288)"),
                                  ("$7F:C000", "$1000", "$4000", "$80:A6E7 ($80:D5D8, $82:C499, $82:C5F5)")]:
        rows.append("\t".join(["dma_queue", src, "VRAM word " + vword, size, "-", who, "-", "table (65816 code)"]))
    # bank-$7F windows the converters read, located in the boot blocks
    for what, addr, size, block, off in [
            ("palette sets (192 B each, BG palettes 2-7)", 0x7F8000, "192 n", 0x88BB00, 0),
            ("colour-cycle sets $83C0/$8400/$8440", 0x7F83C0, "$C0", 0x88BB00, 0x3C0),
            ("title-card pictures (DMA $80:A6E7)", 0x7FC000, "$1000", 0x87F500, 0),
            ("BG3 picture tiles (DMA $80:A649 / $80:A6BC)", 0x7FD000, "$0800", 0x87F500, 0x1000),
            ("HUD portraits (64 B each)", 0x7FD800, "64 n", 0x87F500, 0x1800)]:
        rows.append("\t".join(["wram_7f", fa(addr), "-", size, "-", "unpack " + fa(block) + " +$%04X" % off,
                               "all", "table; inside the boot block (dumps: the block is intact in every dump)"]))
    for d in opt.get("--dma", []):
        seen = {}
        for line in open(d):
            f = line.rstrip("\n").split("\t")
            if f[0] == "frame" or len(f) < 10:
                continue
            bank = int(f[5][:2], 16)
            if bank < 0x80:
                continue
            tgt = {"18": "VRAM word " + f[7], "19": "VRAM word " + f[7], "22": "CGRAM " + f[8], "04": "OAM"}.get(f[4], "B$21" + f[4])
            k = (f[5], f[6], tgt)
            seen.setdefault(k, [int(f[0]), 0])[1] += 1
        for (src, size, tgt), (fr, n) in sorted(seen.items()):
            rows.append("\t".join(["dma_rom", "$" + src.upper(), tgt, size, "-", "-", "intro",
                                   "recording %s (first frame %d, %d times)" % (d, fr, n)]))
    intro = set()
    for r in rows:
        f = r.split("\t")
        if f[0] == "dma_rom":
            intro.add((f[1], f[3]))
    static_src = {}
    for r in rows[1:]:
        f = r.split("\t")
        if f[0].startswith(("gfx_pack", "map", "cells", "boot", "font", "blk")):
            static_src[int(f[1][1:3] + f[1][4:], 16)] = f[0]
    if opt.get("--raw"):
        rows.extend(fold_raw(opt["--raw"], static_src, intro))
    open(sys.argv[2], "w").write("\n".join(rows) + "\n")
    kinds = {}
    for r in rows[1:]:
        k = r.split("\t")[0]
        k = "gfx_pack" if k.startswith("gfx_pack") else k
        kinds[k] = kinds.get(k, 0) + 1
    print(kinds)


if __name__ == "__main__":
    main()
