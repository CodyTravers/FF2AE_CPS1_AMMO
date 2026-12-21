"""Check the ROM image layer (ff2_image.py) against Mesen dumps (development tool; reads captures, not shipped).

usage: python3 -I check_image_layer.py <ff2.sfc> <out.tsv> [--root <dir holding captures/ and out/>] [--stride k]

Rows: set, region, bytes compared, bytes matching, notes. A region whose label starts "not this screen's",
"area load pending" or names a load caught part way is not a comparison (bytes compared only, 0 matching):
it says what the bytes are instead.

VRAM  The 64 KB are cut into segments at every boundary of the loads in ff2_image.VRAM_JOBS and of the dump's
      area image ($80:A56F). A segment is explained when one load that covers it matches all of its known
      bytes; that load is named. The candidates come from FF2's code, so this identifies which of FF2's loads
      last wrote a segment (the history decides it: the stage card replaces the BG3 font, stage 1 never
      loads $7F:D000); nothing is fitted to the capture. Run-time regions are not compared: the BG3 tilemap
      $4C00-$4FFF (the card's rows $4EE0-$4FFF are counted when whole), the BG1 / BG2 tilemaps $5000-$5FFF,
      the OBJ area $6000-$7FFF (a dump's .ppu must give these bases). The portrait slots $4080-$40FF are
      checked per 64-byte slot against the 32 portraits. Area: $ADC6 of a full work-RAM dump, the aNN_ of
      the file name, else identified (the area whose whole image the VRAM holds).
      Segments outside the area image that no load matches are not this screen's: another area's image,
      the scene font's DMA tail (bank $7F as $80:A674 left it), power-on noise (Mesen's random power-on
      VRAM), or other leftovers. Inside the area image: another area's image still there (load pending),
      else "unexplained".
CGRAM per palette (BG3's 4-colour palettes 0-7, the 4bpp palettes 2-15) against ff2_image.cgram_loads,
      the palette sets ($80:8E32), the cycle states ($81:F0A6), the script palette picks (PALETTE_PICKS),
      the card's palette states ($82:C78C), the sprite palettes ($80:8102: with full work RAM the id the
      cache $7E:252B gives the slot, else identified by content), each also through FF2's fade ($201F),
      dim ($80:8DD5) and the continue screen's grey steps ($80:E80D); the boot fill $FFFF ($80:8ABD); the bar
      colours ($82:CB93 / $82:CD0A) and the card's blink (palette 1).
WRAM  (full 128 KB dumps) $7F:0000 = the area map, with FF2's recorded block copies ($80:A340, the chain's
      bgcopy.tsv, frames up to the dump, keep set) replayed through page_table when it differs; the page
      table $7E:AB67 ($80:9031); $7E:E000 = the cells (differences inside $80:F211's blocks named);
      $7F:8000 / $7F:C000 = the boot blocks.
"""
import glob
import os
import re
import sys
from collections import Counter, defaultdict

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ff2_image as fi  # noqa: E402

RUNTIME = [(0x4C00, 0x5000, "bg3_map"), (0x5000, 0x6000, "bg12_maps"), (0x6000, 0x8000, "obj")]
PORTRAIT_SLOTS = (0x4080, 0x4100)

# (set name, glob of dump bases (no extension), stride, area if the dumps carry no work RAM and no aNN_ name)
SETS = [
    ("stages_2p", "captures/stages_2p/seg*/dumps/a*.vram", 1, None),
    ("stages_2p_gameover", "captures/stages_2p_gameover/seg*/dumps/a*.vram", 1, None),
    ("ending_o3", "captures/m3/stage6/ending/dumps_o3/a*.vram", 1, None),
    ("rul_endshots", "out/rul/endshots/dumps/a*.vram", 1, None),
    ("m3b_pres_dumps", "out/m3b_pres/*/dumps/a*.vram", 1, None),
    ("m3c_dumps", "out/m3c_*/*/dumps/a*.vram", 1, None),
    ("hud_extra", "out/hud_extra/*/a*.vram", 25, None),
    ("stage1_full", "captures/stage1_full_w*/video/f*.vram", 10, None),
    ("stage1_video", "captures/stage1_video/seg*/video/f*.vram", 50, None),
    ("boot1", "out/pres/boot1/video/f*.vram", 1, None),
    ("clear", "out/pres/clear/video/f*.vram", 1, None),
    ("m3b_pres", "out/m3b_pres/*/video/f*.vram", 1, None),
    ("ff2_title", "out/ff2_title/*/video/f*.vram", 1, None),
    ("sel", "captures/sel_*/video/f*.vram", 1, None),
    ("cont", "captures/cont_*/video/f*.vram", 1, None),
]
RECIPES = list(fi.SCREENS.items())
CHAIN_READS = [  # the frames tools/build/build_assets.sh reads (always checked)
    "captures/stage1_full/f03400", "captures/stage1_full/f06984", "captures/stage1_video/seg8/video/f51064",
    "captures/stage1_video/seg16/video/f99120", "out/pres/boot1/video/f01236", "out/pres/boot1/video/f01000",
    "out/pres/boot1/video/f01072", "out/pres/boot1/video/f01092", "captures/sel_maki/video/f01400",
    "captures/sel_haggar/video/f01400", "captures/sel_carlos/video/f01400",
    "captures/stages_2p/seg10/dumps/a06_play_f146076", "captures/stages_2p/seg50/dumps/a22_start_f305634",
    "captures/stages_2p/seg50/dumps/a32_win0_0_f305992", "captures/stages_2p/seg50/dumps/a33_play_f306565",
    "captures/m3/stage6/ending/dumps_o3/a34_f307300", "captures/m3/stage6/ending/dumps_o3/a35_f311000",
    "captures/m3/stage6/ending/dumps_o3/a36_f312200", "captures/m3/stage6/ending/dumps_o3/a24_f312650",
    "out/pres/clear/video/f109390", "out/pres/clear/video/f109420", "out/ff2_title/logo/video/f007200",
    "captures/cont_1p/video/f001540",
]
WRAM_SETS = ["captures/stages_2p/seg*/dumps/a*.wram", "captures/stages_2p_gameover/seg*/dumps/a*.wram",
             "captures/m3/stage6/ending/s2p_750o*/wram_*.bin", "out/rul/endshots/dumps/a*.wram",
             "captures/rec2/objects60/s2p_502/wram_*.bin", "captures/rec2/objects60/s2p_508/wram_051060.bin",
             "captures/rec2/objects60/s2p_516/wram_099120.bin"]


def frame_of(path):
    m = re.search(r"f(\d+)$", path)
    return int(m.group(1)) if m else None


def read(path):
    return open(path, "rb").read() if os.path.exists(path) else None


def check_recipe(ctx, v, area, stat, tag):
    """The first RECIPES kind the dump holds: (name, bytes compared) or (None, 0)."""
    v = np.frombuffer(v, np.uint8)
    keep = np.ones(0x10000, bool)
    for a, b, _ in RUNTIME:
        keep[2 * a:2 * b] = False
    slots = slice(2 * PORTRAIT_SLOTS[0], 2 * PORTRAIT_SLOTS[1])
    for name, jobs in RECIPES:
        if ("area" in jobs) != (area is not None):
            continue
        key = (name, area)
        if key not in ctx.recipe_cache:
            img, mask = fi.vram_image(ctx.rom, jobs, area)
            ctx.recipe_cache[key] = (np.frombuffer(bytes(img), np.uint8),
                                     np.frombuffer(bytes(mask), np.uint8).astype(bool))
        img, mask = ctx.recipe_cache[key]
        m = mask & keep
        m[slots] = False
        if not np.array_equal(v[m], img[m]):
            continue
        sl = v[slots]
        for k in range(4):                     # each slot: the job's bytes or one of the portraits
            s64 = sl[64 * k:64 * k + 64]
            if not (np.array_equal(s64, img[slots][64 * k:64 * k + 64]) or
                    any(np.array_equal(s64, p) for p in ctx.portraits)):
                break
        else:
            n = int(m.sum()) + int(mask[slots].sum())
            stat[(tag, "screen: " + name)][0] += n
            stat[(tag, "screen: " + name)][1] += n
            return name, n
    stat[(tag, "screen: none holds (see the segment rows)")][0] += 1
    return None, 0


class Ctx:
    def __init__(self, rom):
        self.rom = rom
        self.areas = [np.frombuffer(fi.area_gfx(rom, a), np.uint8) for a in range(fi.AREAS)]
        self.jobs = []                       # (name, byte start, data, mask)
        for name in fi.VRAM_JOBS:
            w, d, m, _ = fi.vram_job(rom, name)
            self.jobs.append((name, 2 * w, np.frombuffer(d, np.uint8), np.frombuffer(m, np.uint8).astype(bool)))
        self.portraits = [np.frombuffer(p, np.uint8) for p in fi.portraits(rom)]
        self.b8000 = fi.boot_7f8000(rom)
        self.nsets = (0x3540 // 192)
        self.sf = np.frombuffer(fi.scene_font_block(rom), np.uint8)
        self.bars = fi.bar_colours(rom)
        self.recipe_cache = {}
        self.picks = {r: fi.picked_palettes(rom, r) for r in (2, 4, 7)}
        self.card_states = fi.card_palette_states(rom)
        self.card_map = np.frombuffer(fi.vram_job(rom, 'card_map')[1], np.uint8)
        self.maps = [fi.area_map(rom, a) for a in range(fi.AREAS)]


def runtime_ranges(ppu):
    """Run-time byte ranges; with a .ppu, its tilemap bases and OBJ base (must equal the fixed ones)."""
    rr = [(2 * a, 2 * b, n) for a, b, n in RUNTIME]
    if ppu:
        maps = sorted(int(x) for x in re.findall(r"map (\d+)", ppu))
        obj = re.search(r"oam base (\d+)", ppu)
        assert maps == [0x4C00, 0x5000, 0x5800] and obj and int(obj.group(1)) == 0x6000, ppu
    return rr


def check_vram(ctx, v, area, ppu, stat, notes, tag, trace=None):
    v = np.frombuffer(v, np.uint8)
    rr = runtime_ranges(ppu)
    img = ctx.areas[area] if area is not None else None
    writers = [("area%02d" % area, 0, img, np.ones(len(img), bool))] if img is not None else []
    writers += ctx.jobs
    cuts = {0, 0x10000}
    for _, s, d, m in writers:
        cuts |= {s, s + len(d)}
    for a, b, _ in rr:
        cuts |= {a, b}
    cuts |= {2 * PORTRAIT_SLOTS[0] + 64 * k for k in range(5)}
    cuts = sorted(c for c in cuts if 0 <= c <= 0x10000)
    cm = ctx.card_map
    if np.array_equal(v[2 * 0x4EE0:2 * 0x4EE0 + len(cm)], cm):  # the card's tilemap rows ($82:C7C2), inside BG3's map
        stat[(tag, "card_map (BG3 tilemap rows, counted when whole)")][0] += len(cm)
        stat[(tag, "card_map (BG3 tilemap rows, counted when whole)")][1] += len(cm)
    for lo, hi in zip(cuts, cuts[1:]):
        if any(a <= lo and hi <= b for a, b, _ in rr):
            continue
        seg = v[lo:hi]
        cover = []
        for name, s, d, m in writers:
            if s <= lo and hi <= s + len(d):
                mm = m[lo - s:hi - s]
                if mm.any():
                    cover.append((name, d[lo - s:hi - s], mm))
        if 2 * PORTRAIT_SLOTS[0] <= lo < 2 * PORTRAIT_SLOTS[1]:
            cover += [("portrait%02d" % k, p, np.ones(64, bool)) for k, p in enumerate(ctx.portraits)]
        if not cover:
            continue
        hit = next((c for c in cover if np.array_equal(seg[c[2]], c[1][c[2]])), None)
        in_area = img is not None and hi <= len(img)
        if hit is not None:
            n = int(hit[2].sum())
            name = re.sub(r"\d+$", "", hit[0]) if hit[0].startswith("portrait") else hit[0]
            key = "area" if area is not None and hit[0] == "area%02d" % area else name
            if trace is not None:
                trace.append((lo // 2, hi // 2, key))
            stat[(tag, key)][0] += n
            stat[(tag, key)][1] += n
            continue
        if not in_area:                          # not written by this screen's area load: earlier screens
            for a2, im in enumerate(ctx.areas):
                if hi <= len(im) and np.array_equal(seg, im[lo:hi]):
                    stat[(tag, "not this screen's: an earlier area's image")][0] += hi - lo
                    break
            else:
                sf_tail = 0x4000 + len(ctx.sf) <= lo and hi <= 0x8000
                tail_map = sf_tail and max(int((seg[:max(0, min(hi, 0x4000 + len(m)) - lo)] ==
                                                np.frombuffer(m, np.uint8)[lo - 0x4000:hi - 0x4000]).sum())
                                           for m in ctx.maps if len(m) > lo - 0x4000) * 2 >= hi - lo
                k = ("not this screen's: scene_font DMA tail (bank $7F as left)" if sf_tail and
                     np.array_equal(v[0x4000:0x4000 + len(ctx.sf)], ctx.sf) else
                     "not this screen's: scene_font DMA tail (an area's map, as edited)" if tail_map else
                     "not this screen's: power-on noise" if noise(seg) else "not this screen's: unidentified")
                stat[(tag, k)][0] += hi - lo
                notes[(tag, k)].append("$%04X-$%04X" % (lo // 2, hi // 2 - 1))
            continue
        for a2, im in enumerate(ctx.areas):       # the area's load not run yet: another area's image there
            if a2 == area or lo >= len(im):
                continue
            n = min(hi, len(im)) - lo
            rest_ok = np.array_equal(seg[n:], img[lo + n:hi])
            if np.array_equal(seg[:n], im[lo:lo + n]) and (rest_ok or n >= 1024):
                k = "area load pending: another area's image in place of this area's"
                stat[(tag, k)][0] += n if not rest_ok else hi - lo
                notes[(tag, k)].append("a%s: area %02d's to $%04X" % (area, a2, (lo + n) // 2))
                if not rest_ok:
                    k2 = "area load pending: unidentified after the other image"
                    stat[(tag, k2)][0] += hi - lo - n
                    notes[(tag, k2)].append("a%s $%04X-$%04X" % (area, (lo + n) // 2, hi // 2 - 1))
                break
        else:
            same = int((seg == img[lo:hi]).sum())
            stat[(tag, "area")][0] += hi - lo
            stat[(tag, "area")][1] += same
            stat[(tag, "unexplained")][0] += hi - lo - same
            notes[(tag, "unexplained")].append("a%s $%04X-$%04X %d" % (area, lo // 2, hi // 2 - 1, hi - lo - same))


def noise(seg):
    """Power-on VRAM (Mesen's random power-on state): no zero runs, many distinct values."""
    n = len(seg)
    return n >= 64 and int((seg == 0).sum()) < n // 16 and len(np.unique(seg)) >= min(200, n // 3)


def name_of(tag, area):
    return "%s a%s" % (tag, area)


def check_cgram(ctx, c, wram, stat, notes, tag):
    """Per palette: BG3's 4-colour palettes 0-7 (8 bytes), the 4bpp palettes 2-15 (32 bytes)."""
    rom = ctx.rom
    fade_f = (wram[0x201F] & 0x1F) if wram is not None else None
    slots = fi.sprite_slots(wram) if wram is not None else None
    loads = fi.cgram_loads(rom)
    whole_set = any(fi.palette_set(rom, n) == c[0x40:0x100] for n in range(ctx.nsets))
    units = [(8 * p, 8, "bg3 pal %d" % p) for p in range(8)] + [(32 * p, 32, "pal %d" % p) for p in range(2, 16)]
    for off, size, uname in units:
        got = c[off:off + size]
        cands = []                                # (label, bytes)
        for name, (routine, lo, data) in loads.items():
            if lo <= off and off + size <= lo + len(data):
                cands.append(("%s %s" % (routine, name), data[off - lo:off - lo + size]))
        p = off // 32
        if size == 32 and 2 <= p <= 7:
            for n in range(ctx.nsets):
                cands.append(("$80:8E32 set" if whole_set else "$80:8E32 set (rows 2-7 not one set)",
                              fi.palette_set(rom, n)[off - 0x40:off - 0x40 + 32]))
            if p in (2, 6):
                for st in range(3):
                    cands.append(("$81:F0A6 cycle", fi.cycle_state(rom, st)[0 if p == 2 else 1]))
        if size == 32 and p >= 8:
            if slots is not None and (p - 8) in slots:
                pid = slots[p - 8]
                ref = bytes(wram[0x25BD:0x25DD]) if pid == 0x48 else fi.palette(rom, pid)
                cands.insert(0, ("$80:8102 cached id" + (" $48 ($7E:25BD)" if pid == 0x48 else ""), ref))
                cands += [("$80:8102 id (not the cached one: identified)", fi.palette(rom, i)) for i in range(0x48)]
            else:
                k = "$80:8102 id (identified)" if slots is None else "$80:8102 id (slot not cached: identified)"
                cands += [(k, fi.palette(rom, i)) for i in range(0x48)]
        if size == 32:
            cands += [("%s pick" % r, d) for r, _, d in ctx.picks.get(p, [])]
        if size == 8 and off >= 0x20:              # $80:BB0B: $7F:E480,X; X = 32 k
            cands += [("$80:BB0B $7F:E480+%d" % (32 * k), fi.window_7f(rom, 0x7FE480 + 32 * k + off - 0x20, 8))
                      for k in range(8)]
        if size == 8 and off != 8:
            st = ctx.card_states
            cands += [("$82:C78C card state", st[x:x + 8]) for x in range(off % 8, len(st) - 7, 8)]
        label = next((k for k, d in cands if d == got), None)
        if label is None and not any(got):
            label = "all zero (black: no source identifiable)"
        if label is None and got == b"\xff\x7f" * (size // 2):
            label = "$80:8ABD boot fill $FFFF"
        if label is None and size == 32 and 2 <= p <= 7:
            label = next(("$80:8DD5 dim of " + k for k, d in cands if fi.dim(d) == got), None)
        if label is None and size == 32:
            label = next(("$80:E80D toward grey of " + k for st in range(1, 17) for k, d in cands
                          if fi.toward_grey(d, st) == got), None)
        if label is None and size == 32 and p >= 8:       # OBJ colour 0 is transparent (never shown)
            lab = next((k for k, d in cands if d[2:] == got[2:]), None) or next(
                ("$80:E80D toward grey of " + k for st in range(1, 17) for k, d in cands
                 if fi.toward_grey(d, st)[2:] == got[2:]), None)
            label = lab + " (colours 1-15; colour 0 transparent)" if lab else None
        if label is None and size == 32:                  # $80:E80D's loop caught between two steps
            for st in range(1, 17):
                for k, d in cands:
                    a, b = fi.toward_grey(d, st), fi.toward_grey(d, st - 1)
                    j = next((j for j in range(2, 32, 2) if got[j:j + 2] != a[j:j + 2]), 32)
                    if j < 32 and got[2:j] == a[2:j] and got[j:] == b[j:]:
                        label = "$80:E80D toward grey of %s (loop between steps, colour 0 transparent)" % k
                        break
                if label:
                    break
        if label is None:
            fs = ([fade_f] if fade_f else []) + [f for f in range(1, 32) if f != fade_f]
            hit = next(((k, f) for f in fs for k, d in cands if fi.fade(d, f) == got), None)
            if hit:
                label = hit[0] + (" faded ($201F)" if hit[1] == fade_f else " faded (fade identified)")
        if label is None and size == 32 and p >= 8:       # $80:8102's MVN caught part way: new id over old
            ids = [(k, d) for k, d in cands if "id" in k]
            for ka, a in ids:
                j = prefix(got, a)
                if 2 <= j < 32 and any(got[j:] == b[j:] for _, b in ids):
                    label = "$80:8102 MVN caught part way (one id over another)"
                    break
        if label is None and size == 8 and 4 <= off // 8 <= 7:   # a bar colour in colour 2
            for k, d in cands:
                if got[:4] == d[:4] and got[6:] == d[6:] and got[4:6] in ctx.bars:
                    label = "%s + bar colour ($82:CB93 / $82:CD0A)" % k
                    break
        if label is None and size == 8 and off == 8:        # the card's flag blink (palette 1, colours 1-3)
            for k, d in cands:
                if "card" in k and got[:2] == d[:2]:
                    label = "%s + blink colours (palette 1)" % k
                    break
        key = "cgram " + (re.sub(r" faded \d+", " faded", label) if label else "unexplained")
        stat[(tag, key)][0] += size
        if label:
            stat[(tag, key)][1] += size
        else:
            notes[(tag, key)].append("%s %s" % (uname, got.hex()))


def copies_by_chain(root):
    """{chain dir: [(frame, area, copy)]} from every segment's bgcopy.tsv ($80:A340's recorded calls)."""
    out = defaultdict(list)
    for p in glob.glob(os.path.join(root, "captures/*/seg*/bgcopy.tsv")) + glob.glob(
            os.path.join(root, "captures/m3/stage6/ending/*/bgcopy.tsv")):
        chain = os.path.dirname(os.path.dirname(p)) if "/seg" in p else os.path.dirname(p)
        for line in open(p):
            f = line.split()
            if len(f) >= 11 and f[0] == "bgcopy":
                v = [int(x) for x in f[1:12]]
                out[chain].append((v[9], v[0], tuple(v[1:9])))
    for k in out:
        out[k] = sorted(set(out[k]))
    return out


def replay_map(w, area_map, copies, pages):
    """area_map at $7F:0000, then $80:A340's copies with $2029 (keep) set: width x rows 8x8 entries
    through the page table $7E:AB67 (as build_stage_assets.apply_copy)."""
    bank = bytearray(w[0x10000:0x20000])
    bank[:len(area_map)] = area_map
    touched = set()

    def at(x, y):
        p = pages[((y >> 8) & 7) * 32 + ((x >> 8) & 31)]
        return None if p == 0xFFFF else p + (((y & 255) >> 3) * 32 + ((x & 255) >> 3)) * 2
    for sx, sy, dx, dy, width, rows, keep, _a in copies:
        if not keep:
            continue
        for ty in range(rows):
            for tx in range(width):
                s, d = at(sx + tx * 8, sy + ty * 8), at(dx + tx * 8, dy + ty * 8)
                if s is not None and d is not None and d + 2 <= len(area_map):
                    bank[d:d + 2] = bank[s:s + 2]
                    touched |= {d, d + 1}
    return bank, touched


def prefix(a, b):
    n = min(len(a), len(b))
    k = 0
    while k < n and a[k] == b[k]:
        k += 1
    return k


def explain_map(ctx, got, replayed, area):
    """A map window that is not the area's map: a load into $7F:0000 caught part way (the routine
    writes in address order, so it holds the new block up to some k and the older contents after it),
    or another area's map / graphics still there."""
    rom = ctx.rom
    gfx = fi.area_gfx(rom, area)
    k = prefix(got, replayed)
    n = min(len(gfx), len(got))
    if k >= 16 and got[k:n] == gfx[k:n]:
        return "map unpack ($80:A5F7) under way over the area's graphics"
    for name, x in (("graphics ($80:A56F)", gfx), ("scene font ($80:A674)", fi.scene_font_block(rom)),
                    ("$88:B500 ($80:A712)", fi.unpack(rom, fi.BLK_B500))):
        k = prefix(got, x)
        if k >= 16 and got[k:] == replayed[k:]:
            return "%s unpack under way over the map" % name
        if k >= 16 and k == min(len(x), len(got)):
            return "%s in bank $7F, map not unpacked yet" % name
        if k >= 64:
            return "%s unpack under way (after it: earlier contents)" % name
    for a2 in range(fi.AREAS):
        if a2 != area and len(ctx.maps[a2]) >= len(got) and got == ctx.maps[a2][:len(got)]:
            return "another area's map in bank $7F (area %02d)" % a2
    return None


def check_wram(ctx, path, w, copies, stat, notes):
    rom = ctx.rom
    area = w[0xADC6]
    if area >= fi.AREAS:
        return None
    tag = "wram"
    m = fi.area_map(rom, area)
    fr = frame_of(os.path.splitext(path)[0]) or frame_of(path.replace("wram_", "f").replace(".bin", ""))
    mine = [c for f, a, c in copies if a == area and fr is not None and f <= fr]
    got = w[0x10000:0x10000 + len(m)]
    if got == m:
        stat[(tag, "map as loaded")][0] += len(m)
        stat[(tag, "map as loaded")][1] += len(m)
    else:
        bank, touched = replay_map(w, m, mine, fi.page_table(rom, area))
        if bytes(bank[:len(m)]) == got:
            stat[(tag, "map + copies")][0] += len(m)
            stat[(tag, "map + copies")][1] += len(m)
        else:
            k = explain_map(ctx, got, bytes(bank[:len(m)]), area)
            if k:
                stat[(tag, k)][0] += len(m)
                notes[(tag, k)].append("%s a%02d" % (os.path.relpath(path), area))
            else:
                diff = [i for i in range(len(m)) if bank[i] != got[i]]
                stat[(tag, "map + copies")][0] += len(m)
                stat[(tag, "map + copies")][1] += len(m) - len(diff)
                stat[(tag, "map unexplained")][0] += len(diff)
                notes[(tag, "map unexplained")].append("%s a%02d %d bytes from $7F:%04X (%d copies)" % (
                    os.path.relpath(path), area, len(diff), diff[0], len(mine)))
    pt = fi.page_table(rom, area)
    got_pt = [w[0xAB67 + 2 * i] | (w[0xAB68 + 2 * i] << 8) for i in range(256)]
    k = "page table $7E:AB67" if got_pt == pt else "page table: area load not done (same dumps as the map's)"
    stat[(tag, k)][0] += 512
    stat[(tag, k)][1] += 512 if got_pt == pt else 0
    if got_pt != pt:
        notes[(tag, k)].append("%s a%02d" % (os.path.relpath(path), area))
    c = fi.area_cells(rom, area)
    gc = w[0xE000:0xE000 + len(c)]
    if c:
        diff = [i for i in range(len(c)) if c[i] != gc[i]]
        brk = [i for i in diff if (0x300 <= i < 0x400 or 0x700 <= i < 0x800) and area in (4, 5)
               and gc[i & ~1:(i & ~1) + 2] == b"\x01\x00"]
        stat[(tag, "cells")][0] += len(c)
        stat[(tag, "cells")][1] += len(c) - len(diff)
        if brk:
            stat[(tag, "cells: $80:F211 wall-break $0001")][0] += len(brk)
        if len(diff) > len(brk):
            stat[(tag, "cells unexplained")][0] += len(diff) - len(brk)
            notes[(tag, "cells unexplained")].append("%s a%02d" % (path, area))
    for base, blk, k in ((0x18000, ctx.b8000, "boot $7F:8000"), (0x1C000, fi.boot_7fc000(rom), "boot $7F:C000")):
        got = w[base:base + len(blk)]
        same = sum(1 for i in range(len(blk)) if got[i] == blk[i]) if got != blk else len(blk)
        stat[(tag, k)][0] += len(blk)
        stat[(tag, k)][1] += same
    return area


def main():
    args = sys.argv[1:]
    root = "."
    stride_mul = 1
    if "--root" in args:
        i = args.index("--root")
        root = args[i + 1]
        del args[i:i + 2]
    if "--stride" in args:
        i = args.index("--stride")
        stride_mul = int(args[i + 1])
        del args[i:i + 2]
    rom = fi.load_rom(args[0])
    ctx = Ctx(rom)
    stat = defaultdict(lambda: [0, 0])          # (tag, region) -> [compared, matching]
    notes = defaultdict(list)
    dumps = Counter()
    seen = set()
    todo = []
    for name, pat, stride, area in SETS:
        files = sorted(glob.glob(os.path.join(root, pat)))
        for k, f in enumerate(files):
            base = f[:-5]
            if k % (stride * stride_mul) == 0 or os.path.relpath(base, root) in CHAIN_READS:
                todo.append((name, base, area))
    for b in CHAIN_READS:
        p = os.path.join(root, b)
        if os.path.exists(p + ".vram") and not any(os.path.realpath(t[1] + ".vram") == os.path.realpath(p + ".vram")
                                                   for t in todo):
            todo.append(("chain_reads", p, None))
    ident = Counter()
    kinds = Counter()
    chain_real = {os.path.realpath(os.path.join(root, b) + ".vram") for b in CHAIN_READS}
    chain_rows = []
    for name, base, area in todo:
        key = os.path.realpath(base + ".vram")
        if key in seen:
            continue
        seen.add(key)
        v = read(base + ".vram")
        if v is None or len(v) != 0x10000:
            continue
        w = read(base + ".wram")
        w = w if w is not None and len(w) == 0x20000 else None
        m = re.search(r"/a(\d\d)_", base)
        if w is not None and w[0xADC6] < fi.AREAS:
            area = w[0xADC6]
        elif m:
            area = int(m.group(1))
        elif area is None:                          # identified: the area whose full image VRAM holds
            vv = np.frombuffer(v, np.uint8)
            hits = [a for a, im in enumerate(ctx.areas) if np.array_equal(vv[:len(im)], im)]
            if hits:
                area = max(hits, key=lambda a: len(ctx.areas[a]))
                ident[(name, "%d" % area)] += 1
            else:
                fr = [float((vv[:len(im)] == im).mean()) for im in ctx.areas]
                area = max(range(fi.AREAS), key=lambda a: fr[a])
                if fr[area] < 0.5:                  # no area's image loaded yet (e.g. power-on VRAM)
                    area = None
                    ident[(name, "none (best %.3f)" % max(fr))] += 1
                else:
                    ident[(name, "%d (best, not exact)" % area)] += 1
        dumps[name] += 1
        ppu = read(base + ".ppu")
        rel = os.path.relpath(base, root)
        trace = [] if rel in CHAIN_READS or key in chain_real else None
        check_vram(ctx, v, area, ppu.decode() if ppu else None, stat, notes, name, trace)
        kind, _ = check_recipe(ctx, v, area, stat, name)
        kinds[(name, kind or ("power-on" if area is None else "none"))] += 1
        power_on = kind is None and area is None
        if power_on:                                # before any load: power-on VRAM / CGRAM
            stat[(name, "screen: none holds (see the segment rows)")][0] -= 1
            stat[(name, "screen: power-on, no load yet (CGRAM not checked)")][0] += 1
            notes[(name, "screen: power-on, no load yet (CGRAM not checked)")].append(rel)
        elif kind is None:
            notes[(name, "screen: none holds (see the segment rows)")].append(rel)
        if trace is not None:
            merged = []
            for lo, hi, k in trace:
                if merged and merged[-1][2] == k and merged[-1][1] == lo:
                    merged[-1][1] = hi
                else:
                    merged.append([lo, hi, k])
            chain_rows.append("#chain\t%s\tarea %s\t%s\t%s" % (rel, area, kind, ", ".join(
                "$%04X-$%04X %s" % (lo, hi - 1, k) for lo, hi, k in merged)))
        c = read(base + ".cgram")
        if c is not None and len(c) == 512 and not power_on:
            check_cgram(ctx, c, w, stat, notes, name)
    copies = copies_by_chain(root)
    nw = 0
    for pat in WRAM_SETS:
        for f in sorted(glob.glob(os.path.join(root, pat))):
            w = read(f)
            if len(w) != 0x20000:
                continue
            chain = f.split("/seg")[0] if "/seg" in f else os.path.dirname(f)
            if check_wram(ctx, f, w, copies.get(chain, []), stat, notes) is not None:
                nw += 1
    rows = ["set\tregion\tbytes_compared\tbytes_matching\tnote"]
    for (tag, k), (n, s) in sorted(stat.items()):
        nt = notes.get((tag, k), [])
        rows.append("%s\t%s\t%d\t%d\t%s" % (tag, k, n, s, "; ".join(str(x) for x in nt[:6])
                                            + (" (+%d)" % (len(nt) - 6) if len(nt) > 6 else "")))
    rows.append("")
    for (name, a), n in sorted(ident.items()):
        rows.append("#identified\t%s\tarea %s\t%d dumps" % (name, a, n))
    for name, n in sorted(dumps.items()):
        rows.append("#dumps\t%s\t%d" % (name, n))
    rows.append("#wram_dumps\t%d" % nw)
    for (name, k), n in sorted(kinds.items()):
        rows.append("#screens\t%s\t%s\t%d dumps" % (name, k, n))
    rows += sorted(set(chain_rows))
    open(args[1], "w").write("\n".join(rows) + "\n")
    print("\n".join(r for r in rows if r and not r.startswith("#identified")))


if __name__ == "__main__":
    main()
