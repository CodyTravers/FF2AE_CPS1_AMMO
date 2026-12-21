"""FF2's CAPCOM logo and story intro for CPS-1 (docs/re/intro.md), from your own FF2 ROM.

usage: python3 -I build_intro.py <ff2 rom> --table <table> <assets dir> [--skyline <png>] [--floor ...]
           [--preview <dir>]

  --table        the timeline tools/rombuild/recorded/rb23_intro.tsv over the ROM
                 (tools/rombuild/rb23_screens.IntroSource serves the registers and the memory)
  <assets dir>   out/sandbox_assets
  --preview      writes the converted frames the event script draws (a Python model
                 of the runtime, intro_preview.py) at the docs' key frames, and a sheet of them
  --skyline      area 11's back-layer render (measure_stages.py: out/stage_budget/maps/area11/
                 bg1_map.png): scene D's band shows its skyline (SKYLINE); without it FF2's green bands
  --floor        <region>:<code> or <region>:+<n>: the region's end code (INTRO_SPR_END ...) at least
                 <code>, or n codes past its own end; the codes between are written blank (the ROM gives
                 no cels for the 4 sprite codes FF2's power-on VRAM held; spr:+4 keeps every later
                 builder's codes where they were)

Run after build_continue.py: the tiles go after the continue screen's (sprite codes
from CONT_SPR_END, scroll2 from CONT_SC2_END, scroll3 from CONT_SC3_END, scroll1 from
CONT_SC1_END; scroll1 palettes from CONT_SC1_PAL_END), so the earlier outputs stay as
they are and a second run gives the same assets.

FF2 draws frame f with the VRAM / CGRAM / OAM its dump f - 1 holds (the line-216 IRQ
uploads the next frame's data before the end of the frame; IntroSource.state). Every picture
layer is rendered from those states as SNES colour keys (palette, pen), so the CPS-1
palettes are bound to FF2's colours and follow every palette change FF2 makes:

- a scene's picture layer: its map states over the scene (distinct map / character
  data), in map space over the scroll range the scene uses (columns unwrapped), FF2's
  band of lines 16-215, widened 1.5 times; each pixel's colour is the tuple of the
  key's 4-bit colours over the layer's identity states (every distinct CGRAM state of
  its keys in the scene, or the frames given), so one tile serves every palette state
  and a state is a palette load; blocks of more than 15 colours reduced, palettes
  packed by optimize_palettes, identical tiles shared (no flips). On the scene's
  lowest layer a key black in every state is transparent (the backdrop is black);
- map states: whole-picture states side by side in the tilemap, switched by the
  layer's x (B's three fire frames), or cell patches against the first state (E's
  mouths);
- B's photo: its palettes in colour and in sepia, interpolated by the 68000 in 16
  steps at the frames FF2's blend steps; the fire's tilemap written on the first frame
  its colours are not black (FF2 adds it to the screen: black adds nothing, CPS-1 draws
  it opaque in front of the photo);
- E's Maki: her room inside the circle window as sprites, cut at the step radii
  (CIRCLE_STEPS) and her mouth states; a step shows once FF2's radius reaches it;
- F's eye flames: FF2's sprites (cel, position and palette every frame), drawn opaque;
- the text (BG3, FF2's 8 x 16 intro font): FF2's BG3 map mirrored into scroll1 (rows r
  and r + 32 the same, so scroll1's 512 lines repeat FF2's 256), the cells FF2 writes
  written on the same frames, scroll1's y from BG3's; FF2's text palettes as scroll1
  palettes; in B and D black sprite bars over lines 0-15 and 208-223 hide the text
  outside FF2's band;
- brightness (FF2's $2100 nibble, forced blank black) as the sandbox's pal_level.

Writes the tiles into <assets dir>/gfx.bin and intro_assets.h / .c: the event script
(one list over FF2 frames 368-6611), the rectangles of cells written and cleared, the
patches, the palettes, the sprite cels and the text cells.
"""
import csv
import hashlib
import os
import re
import sys
from collections import Counter, defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from cps1_gfx import best_palette, cps_colour, encode_16, encode_32, encode_8_pair, optimize_palettes, reduce_colours  # noqa: E402
from snes_ppu import decode_tile, oam_entries  # noqa: E402
from cps1_board import board  # noqa: E402

BOARD = board()   # the graphics layout (cps1_board.py, CPS1_BOARD)
SPR_LAST, SC2_LAST, SC3_LAST, SC1_LAST = (BOARD.last("spr"), BOARD.last("sc2") - 1, BOARD.last("sc3") - 1,
                                      BOARD.last("sc1") - 1)   # the scroll layers' last codes stay blank
BLANK = {k: BOARD.blank[k] for k in ("sc1", "sc2", "sc3")}
DIM = {"sc2": 16, "sc3": 32, "spr": 16}
REGION_ID = {"sc1": 1, "sc2": 2, "sc3": 3}
LAYER_CODE = {"spr": 0, "sc1": 1, "sc2": 2, "sc3": 3}
PAGE = {"spr": 0, "sc1": 1, "sc2": 2, "sc3": 3}
T0, T_END = 368, 6611          # the script: CAPCOM's set-up to the story's last frame ($D60E = $FF at 6611)
BAND = (16, 216)               # FF2's lines with layers ($212C by HDMA; forced blank from 216)
TEXT_BAND = (16, 208)          # BG3 lines
TEXT_COL0 = 16                 # scroll1 tilemap column of FF2 BG3 column 0 (24 columns centred, unwidened)
TEXT_PAL0_DEFAULT = 26
BARS_PAL = 31                  # sprite palette of the black bars (all zero)
CIRCLE = (64, 112)             # FF2's circle window centre (x, line)
CIRCLE_STEPS = [9, 18, 27, 36, 45, 56]
FLAMES_MEET = (6578, 6610)     # FF2 moves the eye flames together ($80:B5A1)

# scene: set-up frame, last frame, layer order bottom to top, picture layers
#   bg, region, role; ident: identity frames (default: every distinct CGRAM state of the
#   layer's keys over `shown`); shown: frames the layer is drawn (its art and palettes)
SCENES = [
    dict(key="logo", name="CAPCOM", t0=368, t1=661, order=("sc2", "spr", "sc1", "sc3"),
         layers=[dict(bg=1, region="sc3", role="the logo", shown=(370, 658))]),
    dict(key="A", name="Final Fight's ending", t0=662, t1=929, order=("sc3", "sc2", "spr", "sc1"),
         layers=[dict(bg=2, region="sc3", role="the room", shown=(674, 920)),
                 dict(bg=1, region="sc2", role="the figures", shown=(674, 920))]),
    dict(key="B", name="the photo, the fire, story text 1", t0=930, t1=2179, order=("sc2", "sc3", "sc1", "spr"),
         text=True, bars=True,
         layers=[dict(bg=1, region="sc2", role="the photo", shown=(935, 2177), ident=(1004, 1160), interp=True),
                 dict(bg=2, region="sc3", role="the fire, 3 map frames", shown=(1157, 2177), side=True,
                      from_lit=True)]),
    dict(key="C", name="Mad Gear's leader, lightning", t0=2180, t1=2666, order=("sc2", "sc3", "spr", "sc1"),
         layers=[dict(bg=1, region="sc3", role="the silhouette", shown=(2186, 2655))]),
    dict(key="D", name="the gang, story text 2", t0=2667, t1=3726, order=("sc3", "sc2", "sc1", "spr"),
         text=True, bars=True,
         layers=[dict(bg=2, region="sc3", role="the green bands", shown=(2676, 3727), skyline=True),
                 dict(bg=1, region="sc2", role="the gang", shown=(2676, 3727))]),
    dict(key="E", name="the phone call", t0=3727, t1=5785, order=("sc2", "sc3", "spr", "sc1"),
         text=True,
         layers=[dict(bg=1, region="sc3", role="the office, Haggar's mouths", shown=(3738, 5783), patch=True),
                 dict(bg=2, region="spr", role="Maki's room in the circle, her mouths", shown=(3738, 5783),
                      circle=True)]),
    dict(key="F", name="Haggar and Maki, eyes on fire", t0=5786, t1=T_END, order=("sc2", "sc3", "spr", "sc1"),
         text=True, flames=(6367, T_END),
         layers=[dict(bg=2, region="sc2", role="Maki on dark blue", shown=(5798, 6611), ident=(5900,)),
                 dict(bg=1, region="sc3", role="Haggar", shown=(5798, 6611), ident=(5900,))]),
]
SOUNDS = [(673, 0x0C), (935, 0x19), (2248, 0x25), (2248, 0x31), (3740, 0x47)]   # docs/re/intro.md: FF2's calls
THUNDER = 0x48
# scene D's band: bonus stage 2's (area 11) night skyline in place of FF2's green bands, its
# densest run of tall buildings, FF2 back-layer x 1216-1471 across the layer's loop (x 256-1279 repeats
# every 1,024), lines 36-131 of the layer's map render, at the band's place and size; the figures unchanged
SKYLINE = dict(x0=1216, y0=36, loop=(256, 1280))


def q4(c):
    return tuple((x >> 4) * 17 for x in c)


def snes_rgb(cg, i):
    w = cg[2 * i] | (cg[2 * i + 1] << 8)
    r, g, b = w & 31, (w >> 5) & 31, (w >> 10) & 31
    return ((r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2))


class Capture:
    """the recordings (regs.tsv, lines.tsv, video/fNNNNNN.vram / .cgram / .oam of each directory), with
    IntroSource's interface: only tools/rombuild/rb23_recorded.py uses it, to make and check rb23_intro.tsv"""

    def __init__(self, dirs):
        self.dirs = dirs
        self.regs, self.lines = {}, []
        for d in dirs:
            for r in csv.DictReader(open(os.path.join(d, "regs.tsv")), delimiter="\t"):
                self.regs.setdefault(int(r["frame"]), r)
            for ln in open(os.path.join(d, "lines.tsv")):
                f, s = ln.rstrip("\n").split("\t")
                self.lines.append((int(f), d, s))
        self.lines.sort(key=lambda x: x[0])
        self._d = {}

    def dump(self, f):
        if f in self._d:
            return self._d[f]
        for d in self.dirs:
            p = os.path.join(d, "video", f"f{f:06d}")
            if os.path.exists(p + ".vram"):
                v = tuple(open(p + e, "rb").read() for e in (".vram", ".cgram", ".oam"))
                if len(self._d) > 64:
                    self._d.clear()
                self._d[f] = v
                return v
        raise SystemExit(f"no dump of frame {f}")

    def state(self, f):
        """what frame f is drawn with"""
        return self.dump(f - 1)

    def window1(self, f):
        """window 1's (left, right) at each line of frame f, from the HDMA writes"""
        s = "-"
        for k, d, v in self.lines:
            if k > f:
                break
            if d == self.dirs[0] or k >= 3400:
                s = v
        w = {}
        for t in s.split():
            m = re.match(r"(\w\w)@(\d+)=(\w\w)", t)
            if m:
                w.setdefault(int(m.group(1), 16), []).append((int(m.group(2)), int(m.group(3), 16)))
        if 0x26 not in w:
            return None
        r = self.regs[f]
        cl, cr = int(r["w1l"]), int(r["w1r"])
        ls, rs = dict(w[0x26]), dict(w.get(0x27, []))
        out = []
        for y in range(224):
            cl, cr = ls.get(y, cl), rs.get(y, cr)
            out.append((cl, cr))
        return out


_tiles = {}


def tile_pens(vram, addr, bpp):
    key = (bpp, vram[addr:addr + 8 * bpp])
    t = _tiles.get(key)
    if t is None:
        t = decode_tile(vram, addr, bpp)
        _tiles[key] = t
    return t


def render_keys(vram, map_word, chr_word, bpp, dw, dh):
    """a BG tilemap as rows of keys (palette * colours + pen; -1 pen 0)"""
    tw, th = (64 if dw else 32), (64 if dh else 32)
    out = [[-1] * (tw * 8) for _ in range(th * 8)]
    n = 1 << bpp
    for ty in range(th):
        for tx in range(tw):
            screen = (tx // 32) + (ty // 32) * (2 if dw else 1)
            a = ((map_word + screen * 0x400 + (ty % 32) * 32 + (tx % 32)) * 2) & 0xFFFF
            e = vram[a] | (vram[a + 1] << 8)
            pens = tile_pens(vram, (chr_word * 2 + (e & 0x3FF) * 8 * bpp) & 0xFFFF, bpp)
            base = ((e >> 10) & 7) * n
            hf, vf = (e >> 14) & 1, (e >> 15) & 1
            for y in range(8):
                row = pens[7 - y if vf else y]
                o = out[ty * 8 + y]
                for x in range(8):
                    c = row[7 - x if hf else x]
                    if c:
                        o[tx * 8 + x] = base + c
    return out


def map_hash(cap, f, n):
    r = cap.regs[f]
    vram = cap.state(f)[0]
    m = int(r[f"bg{n}_map"]) * 2
    size = 0x1000 * (2 if r[f"bg{n}_dw"] == "true" else 1)
    return hashlib.md5(vram[m:m + size] + vram[int(r[f"bg{n}_chr"]) * 2:int(r[f"bg{n}_chr"]) * 2 + 0x8000]
                       + r[f"bg{n}_map"].encode() + r[f"bg{n}_chr"].encode()).hexdigest()


def widen_cols(n):
    """CPS-1 columns of n FF2 columns: X shows FF2 column 2X / 3"""
    return n * 3 // 2


class Gfx:
    """the code regions: tiles shared by their data"""

    def __init__(self, gfx, starts):
        self.gfx = gfx
        self.next = dict(starts)
        self.first = dict(starts)
        self.seen = {k: {} for k in starts}
        self.pens = {}                               # (region, code) -> pens (the preview)

    def code(self, region, pens):
        if region == "sc3":
            data, size, last = bytes(encode_32(pens)), 512, SC3_LAST
        elif region == "sc1":
            data, size, last = bytes(encode_8_pair(pens, pens)), 64, SC1_LAST
        else:
            data, size, last = bytes(encode_16(pens)), 128, (SPR_LAST if region == "spr" else SC2_LAST)
        if region == "sc1" and all(c == 15 for r in pens for c in r):
            return BLANK["sc1"]
        seen = self.seen[region]
        if data not in seen:
            n = self.next[region]
            if n > last:
                raise SystemExit(f"{region} region full")
            BOARD.put(self.gfx, region, n, data)
            seen[data] = n
            self.next[region] = n + 1
            self.pens[(region, n)] = [list(r) for r in pens]
        return seen[data]

    def used(self, region):
        return self.next[region] - self.first[region]


class Script:
    def __init__(self):
        self.ev = []                 # (t, order, op, a, b)
        self.rects = []              # (region, col, row, w, h, cells or None)
        self.patches = []            # [(region, col, row, code, attr)]
        self.pals = []               # 16 words
        self.pal_index = {}
        self.cels = []               # [(x, y, code, attr)]
        self.text = []               # (row, col, code, attr)
        self.sepia = []              # (page, slot, n, colour pal first, sepia pal first)
        self.cut = []                # per scene: the rectangles blanking every cell it wrote
        self.n = 0

    def add(self, t, op, a=0, b=0):
        self.ev.append((t, self.n, op, a, b))
        self.n += 1

    def pal(self, words):
        k = tuple(words)
        if k not in self.pal_index:
            self.pal_index[k] = len(self.pals)
            self.pals.append(list(words))
        return self.pal_index[k]


OPS = ["END", "BRIGHT", "LAYERS", "RECT", "PATCH", "SX", "SY", "PAL", "SEPIA", "TEXT", "SPR", "SOUND", "SCENE"]
OP = {k: i for i, k in enumerate(OPS)}


def fit_layer(gfx, region, states, weights_of, report, name, first_pal=0, limit=32):
    """states: list of {(X, y): colour tuple} in CPS-1 tilemap pixels (X, y already offset);
    returns per state {(cx, cy): (code, palette)} and the palettes (colour tuple lists)"""
    dim = DIM[region]
    blocks = []                          # (state, cx, cy, rows of colour or None)
    weights = Counter()
    for si, px in enumerate(states):
        cells = defaultdict(dict)
        for (x, y), c in px.items():
            cells[(x // dim, y // dim)][(x % dim, y % dim)] = c
        for (cx, cy), d in sorted(cells.items()):
            b = [[d.get((i, j)) for i in range(dim)] for j in range(dim)]
            blocks.append((si, cx, cy, b))
            weights.update(d.values())
    changed = 0
    for n, (si, cx, cy, b) in enumerate(blocks):
        cs = {c for r in b for c in r if c is not None}
        if len(cs) > 15:
            m = reduce_colours(cs, 15, weights)
            nb = [[m[c] if c is not None else None for c in r] for r in b]
            changed += sum(1 for r in b for c in r if c is not None and m[c] != c)
            blocks[n] = (si, cx, cy, nb)
    sets = [{c for r in b for c in r if c is not None} for _, _, _, b in blocks]
    pals = optimize_palettes(sets, limit=limit, size=15, weights=weights)
    out = [dict() for _ in states]
    total = 0
    for (si, cx, cy, b), cs in zip(blocks, sets):
        pi, m, _ = best_palette(cs, pals, weights)
        changed += sum(1 for r in b for c in r if c is not None and m[c] != c)
        total += sum(1 for r in b for c in r if c is not None)
        pens = [[15 if c is None else pals[pi].index(m[c]) for c in r] for r in b]
        out[si][(cx, cy)] = (gfx.code(region, pens), first_pal + pi)
    codes = len({c for o in out for c, _ in o.values()})
    report.append(f"  {name}: {len(states)} state(s), {len(blocks)} blocks of {dim} x {dim}, {codes} distinct tiles, "
                  f"{len(pals)} palettes, {changed}/{total} pixels changed by the fit")
    return out, pals


def bind_palettes(pals, colour_keys, key_weight):
    """each palette pen -> the most-used key whose colour tuple it is"""
    best = {}
    for k, c in colour_keys.items():
        if c not in best or key_weight[k] > key_weight[best[c]]:
            best[c] = k
    return [[best[c] for c in p] for p in pals]


FLOOR = {}          # --floor: region -> the least end code written to intro_assets.h
SYNTH_COLOUR = {}   # keys from $10000: colours not in FF2's CGRAM (scene D's skyline), the same in every frame


def pal_words(cg, keys, base=0):
    w = [cps_colour(SYNTH_COLOUR[k] if k >= 0x10000 else q4(snes_rgb(cg, base + k))) for k in keys]
    return w + [0] * (16 - len(w))


def main():
    args = sys.argv[1:]
    preview = None
    if "--preview" in args:
        i = args.index("--preview")
        preview = args[i + 1]
        del args[i:i + 2]
    skyline = None
    if "--skyline" in args:
        i = args.index("--skyline")
        skyline = args[i + 1]
        del args[i:i + 2]
    table = None
    if "--table" in args:
        i = args.index("--table")
        table = args[i + 1]
        del args[i:i + 2]
    while "--floor" in args:
        i = args.index("--floor")
        reg, code = args[i + 1].split(":")
        FLOOR[reg] = code
        del args[i:i + 2]
    if table is None or len(args) != 2:
        raise SystemExit("usage: build_intro.py <ff2 rom> --table <table> <assets dir> [options]")
    rom_path, out = args[0], args[-1]
    sys.path.insert(0, os.path.join(HERE, "..", "rombuild"))
    import ff2_image
    import rb23_screens
    cap = rb23_screens.IntroSource(ff2_image.load_rom(rom_path), table)
    report = []
    hdr = open(os.path.join(out, "continue_assets.h")).read()

    def val(macro):
        return int(re.search(macro + r" (0x[0-9a-fA-F]+|\d+)", hdr).group(1), 0)
    starts = {"spr": val("CONT_SPR_END"), "sc2": val("CONT_SC2_END"), "sc3": val("CONT_SC3_END"), "sc1": val("CONT_SC1_END")}
    text_pal0 = val("CONT_SC1_PAL_END")
    gfx = Gfx(BOARD.load_gfx(os.path.join(out, "gfx.bin")), starts)
    S = Script()
    model = {"scenes": []}

    def bright_of(f):
        r = cap.regs[f]
        return 0 if r["blank"] == "true" else int(r["bright"])

    # ---- brightness over the whole script ----
    last = None
    for f in range(T0, T_END + 1):
        b = bright_of(f)
        if b != last:
            S.add(f, OP["BRIGHT"], b)
            last = b
    for f, sid in SOUNDS:
        S.add(f, OP["SOUND"], sid)

    written = {"sc1": set(), "sc2": set(), "sc3": set()}     # every cell the scene wrote (a cut blanks them)
    live = {"sc1": set(), "sc2": set(), "sc3": set()}        # the cells not blank after the events so far

    def clear_rects(reg, cells):
        """blank rectangles over `cells`: one per run of columns"""
        out = []
        if not cells:
            return out
        cols = sorted({c for c, r in cells})
        runs, run = [], [cols[0]]
        for c in cols[1:]:
            if c == run[-1] + 1:
                run.append(c)
            else:
                runs.append(run)
                run = [c]
        runs.append(run)
        for run in runs:
            rs = sorted({r for c, r in cells if run[0] <= c <= run[-1]})
            S.rects.append((reg, run[0], rs[0], len(run), rs[-1] - rs[0] + 1, None))
            out.append(len(S.rects) - 1)
        return out

    def clear_written(t, spread=1):
        """the scene's end: the cells still not blank, a region a frame (sc1, sc2, sc3: the
        screen is black); the scene's cut list: every cell it wrote"""
        cut = []
        for reg in ("sc1", "sc2", "sc3"):
            cut += clear_rects(reg, written[reg])
        S.cut.append(cut)
        for k, reg in enumerate(("sc1", "sc2", "sc3")):
            for i in clear_rects(reg, live[reg]):
                S.add(t + k * spread, OP["RECT"], 0, i)
            written[reg] = set()
            live[reg] = set()

    sprite_slots_used = set()
    for sc in SCENES:
        t0 = sc["t0"]
        report.append(f"== {sc['key']} {sc['name']} (FF2 frames {sc['t0']}-{sc['t1']})")
        if sc is not SCENES[0]:
            clear_written(t0)
        for slot in sorted(sprite_slots_used):
            S.add(t0, OP["SPR"], slot, 0xFFFF)
        sprite_slots_used = set()
        ids = [LAYER_CODE[x] for x in sc["order"]]
        S.add(t0, OP["LAYERS"], 0, (ids[0] << 6) | (ids[1] << 8) | (ids[2] << 10) | (ids[3] << 12) | 0x0E)
        S.add(t0, OP["SCENE"], SCENES.index(sc))
        S.add(t0, OP["SY"], 1, 0)
        scene_model = dict(key=sc["key"], layers=[])
        model["scenes"].append(scene_model)
        pic_layers = [ly for ly in sc["layers"] if ly["region"] != "spr"]
        lowest = min(pic_layers, key=lambda ly: sc["order"].index(ly["region"])) if pic_layers else None
        pal_slot_next = defaultdict(int)
        put_slot = 0
        for ly in sc["layers"]:
            n, region = ly["bg"], ly["region"]
            fa, fb = ly["shown"]
            frames = list(range(fa, fb + 1))
            r0 = cap.regs[frames[len(frames) // 2]]
            W = 512 if r0[f"bg{n}_dw"] == "true" else 256
            H = 512 if r0[f"bg{n}_dh"] == "true" else 256
            vs = {int(cap.regs[f][f"bg{n}_vs"]) for f in frames}
            if len(vs) != 1:
                raise SystemExit(f"{sc['key']} BG{n}: vertical scroll changes {sorted(vs)[:4]}")
            vs = vs.pop()
            hs = {f: int(cap.regs[f][f"bg{n}_hs"]) for f in frames}
            # map states (distinct map + character data) and the frames showing each
            st_of, st_frames, st_key = {}, [], {}
            for f in frames:
                h = map_hash(cap, f, n)
                if h not in st_key:
                    st_key[h] = len(st_frames)
                    st_frames.append(f)
                st_of[f] = st_key[h]
            # unwrapped columns the scene shows
            umin, umax = min(hs.values()), max(hs.values()) + 255
            # the keys of each state over the band, unwrapped
            arts = []
            for f in st_frames:
                r = cap.regs[f]
                vram = cap.state(f)[0]
                full = render_keys(vram, int(r[f"bg{n}_map"]), int(r[f"bg{n}_chr"]), 4, W == 512, H == 512)
                art = {}
                for y in range(*BAND):
                    row = full[(vs + 1 + y) % H]
                    for u in range(umin, umax + 1):
                        k = row[u % W]
                        if k >= 0:
                            art[(u, y)] = k
                arts.append(art)
            # states by their art (VRAM outside the layer's tiles changes too)
            canon, by_art = [], {}
            for a in arts:
                h = hashlib.md5(repr(sorted(a.items())).encode()).hexdigest()
                by_art.setdefault(h, len(by_art))
                canon.append(by_art[h])
            uniq = {}
            for i, c in enumerate(canon):
                uniq.setdefault(c, i)
            st_of = {f: uniq[canon[s]] for f, s in st_of.items()}
            # frames before the layer's art is loaded show nothing: the layer starts at its first art
            while frames and not arts[st_of[frames[0]]]:
                frames.pop(0)
            if any(not arts[st_of[f]] for f in frames):
                raise SystemExit(f"{sc['key']} BG{n}: an empty map state after the art")
            order_ = []
            for f in frames:
                if st_of[f] not in order_:
                    order_.append(st_of[f])
            arts = [arts[i] for i in order_]
            st_of = {f: order_.index(st_of[f]) for f in frames}
            fa = frames[0]
            hs = {f: hs[f] for f in frames}
            umin, umax = min(hs.values()), max(hs.values()) + 255
            keys = sorted({k for a in arts for k in a.values()})
            key_weight = Counter(k for a in arts for k in a.values())
            # identity states
            if "ident" in ly:
                id_frames = list(ly["ident"])
            else:
                seen, id_frames = set(), []
                for f in frames:
                    cg = cap.state(f)[1]
                    s = tuple(cg[2 * k:2 * k + 2] for k in keys)
                    if s not in seen:
                        seen.add(s)
                        id_frames.append(f)
            colour_of = {}
            for k in keys:
                colour_of[k] = tuple(v for f in id_frames for v in q4(snes_rgb(cap.state(f)[1], k)))
            if ly.get("skyline") and skyline:
                arts, keys, key_weight, colour_of = skyline_art(skyline, arts, colour_of, len(id_frames), report)
                st_of = {f: 0 for f in st_of}
            black = tuple([0] * (3 * len(id_frames)))
            drop_black = ly is lowest
            report.append(f" BG{n} {ly['role']} -> {region}: {len(st_frames)} map state(s), columns {umin}-{umax}, "
                          f"{len(keys)} keys, {len(id_frames)} identity state(s)")
            if ly.get("circle"):
                circle_layer(cap, sc, ly, arts, st_of, colour_of, black, key_weight, gfx, S, report, model, scene_model,
                             pal_slot_next, sprite_slots_used)
                continue
            # CPS-1 placement: widened map space, the phase that needs the fewest blocks
            dim = DIM[region]
            wpx = []
            for art in arts:
                px = {}
                for X in range(widen_cols(umax - umin + 1)):
                    u = umin + (2 * X) // 3
                    for y in range(*BAND):
                        k = art.get((u, y))
                        if k is None:
                            continue
                        c = colour_of[k]
                        if drop_black and c == black:
                            continue
                        px[(X, y)] = c
                wpx.append(px)
            side = ly.get("side")
            step = 0
            if side:
                width = max((max(x for x, y in p) + 1) if p else 0 for p in wpx)
                step = -(-(width + dim) // 512) * 512 if region == "sc3" else -(-(width + dim) // 256) * 256
            best = None
            for phx in range(0, dim, 4 if dim == 32 else 2):
                for phy in range(0, dim, 8):
                    nb = sum(len({((x + phx) // dim, (y + phy) // dim) for x, y in p}) for p in wpx)
                    if best is None or nb < best[0]:
                        best = (nb, phx, phy)
            _, phx, phy = best
            placed = []
            for si, p in enumerate(wpx):
                ox = phx + si * step if side else phx
                placed.append({(x + ox, y + phy): c for (x, y), c in p.items()})
            slot0 = pal_slot_next[PAGE[region]]
            cells, pals = fit_layer(gfx, region, placed, None, report, f"BG{n} {ly['role']}", first_pal=slot0,
                                    limit=32 - slot0 - (1 if region == "spr" else 0))
            pal_slot_next[PAGE[region]] = slot0 + len(pals)
            bound = bind_palettes(pals, {k: c for k, c in colour_of.items()}, key_weight)
            # cells: the first state written as a rectangle (all states side by side for `side`)
            ncols = 2048 // dim if region == "sc3" else 1024 // dim
            if side:
                first_cells = {}
                for c in cells:
                    first_cells.update(c)
            else:
                first_cells = dict(cells[0])
            # the scroll: screen X = 1.5 (u - hs); tilemap x = 1.5 (u - umin) + phx
            def sx(f):
                st = st_of[f]
                return (((hs[f] - umin) * 3) // 2 + phx + (st * step if side else 0) - 64) & 0xFFFF
            sy = (phy - 16) & 0xFFFF
            put_at = fa
            if ly.get("from_lit"):
                put_at = None
                for f in frames:
                    cg = cap.state(f)[1]
                    if any(snes_rgb(cg, k) != (0, 0, 0) for k in keys):
                        put_at = f
                        break
                report.append(f"   first frame with a colour not black: {put_at} (the tilemap written then)")
            rect = make_rect(region, first_cells, ncols)
            S.rects.append(rect)
            # written on the scene's second frame and on (black frames: the clears and palettes on the first)
            # written after the previous scene's clears (sc1, sc2, sc3 on its first three frames: black)
            at = t0 + (3 if sc is not SCENES[0] else 0) + put_slot
            if not ly.get("from_lit") and at >= fa:
                raise SystemExit(f"{sc['key']} BG{n}: no black frame left to write the layer on")
            S.add(put_at if ly.get("from_lit") else at, OP["RECT"], 0, len(S.rects) - 1)
            put_slot += 1
            written[region] |= set(first_cells)
            live[region] |= {k for k, (code, _) in first_cells.items() if code != BLANK[region]}
            # scroll events
            lastx = None
            S.add(t0, OP["SY"], REGION_ID[region], sy)
            for f in frames:
                v = sx(f)
                if v != lastx:
                    S.add(t0 if f == fa else f, OP["SX"], REGION_ID[region], v)
                    lastx = v
            # patch states
            if ly.get("patch"):
                base = cells[0]
                pidx = []
                for si, c in enumerate(cells):
                    diff = [(cx, cy) for cx, cy in set(c) | set(base) if c.get((cx, cy)) != base.get((cx, cy))]
                    lst = []
                    for cx, cy in sorted(diff):
                        code, pal = c.get((cx, cy), (BLANK[region], 0))
                        lst.append((region, cx, cy, code, pal))
                        written[region].add((cx, cy))
                        live[region].add((cx, cy))
                    S.patches.append(lst)
                    pidx.append(len(S.patches) - 1)
                report.append(f"   patches: {[len(S.patches[i]) for i in pidx]} cells per state")
                prev = 0
                for f in frames:
                    if st_of[f] != prev:
                        S.add(f, OP["PATCH"], 0, pidx[st_of[f]])
                        prev = st_of[f]
            elif not side and len(cells) > 1:
                raise SystemExit(f"{sc['key']} BG{n}: {len(cells)} map states and no way to show them")
            # palettes: each frame's words for each of the layer's palettes
            page = PAGE[region]
            if ly.get("interp"):
                fcol, fsep = ly["ident"]
                cw = [S.pal(pal_words(cap.state(fcol)[1], keys_)) for keys_ in bound]
                sw = [S.pal(pal_words(cap.state(fsep)[1], keys_)) for keys_ in bound]
                if cw != list(range(cw[0], cw[0] + len(cw))) or sw != list(range(sw[0], sw[0] + len(sw))):
                    raise SystemExit("the photo's palettes are not consecutive")
                S.sepia.append((page, slot0, len(bound), cw[0], sw[0]))
                for i, p in enumerate(cw):
                    S.add(t0, OP["PAL"], page * 32 + slot0 + i, p)
                # the blend's steps: the frames the photo's colours change (FF2 $80:ABC9 / $80:ABE2)
                lastcg, steps = None, []
                for f in frames:
                    cg = cap.state(f)[1]
                    s = b"".join(cg[2 * k:2 * k + 2] for k in keys)
                    if lastcg is not None and s != lastcg:
                        steps.append(f)
                    lastcg = s
                for i, f in enumerate(steps):
                    S.add(f, OP["SEPIA"], round(16 * (i + 1) / len(steps)), len(S.sepia) - 1)
                report.append(f"   sepia blend: {len(steps)} steps at frames {steps[0]}-{steps[-1]} "
                              f"(every {steps[1] - steps[0]} frames)")
            else:
                lastw = [None] * len(bound)
                states_n = set()
                last_lit = fa
                for f in frames:
                    cg = cap.state(f)[1]
                    for i, keys_ in enumerate(bound):
                        w = pal_words(cg, keys_)
                        if any(v & 0x0FFF for v in w):
                            last_lit = f
                        if w != lastw[i]:
                            S.add(t0 if f == fa else f, OP["PAL"], page * 32 + slot0 + i, S.pal(w))
                            lastw[i] = w
                            states_n.add(tuple(w))
                report.append(f"   palette words: {len(states_n)} distinct palettes over the scene")
                if last_lit < fb - 8 and not side:
                    # black for the rest of the scene (F's picture fades, the flames stay): blanked then
                    at = last_lit + 1 + put_slot
                    for i in clear_rects(region, set(first_cells) & live[region]):
                        S.add(at, OP["RECT"], 0, i)
                    live[region] -= set(first_cells)
                    report.append(f"   black from frame {last_lit + 1}: its cells blanked at {at}")
            scene_model["layers"].append(dict(region=region, bg=n))
        # ---- text (BG3) ----
        if sc.get("text"):
            text_layer(cap, sc, gfx, S, report, written, live, text_pal0)
        if sc.get("bars"):
            S.cels.append(bars_cel(gfx))
            S.add(t0, OP["SPR"], 0, len(S.cels) - 1)
            S.add(t0, OP["PAL"], 0 * 32 + BARS_PAL, S.pal([0] * 16))
            sprite_slots_used.add(0)
        if sc.get("flames"):
            sc["assets"] = out
            flames(cap, sc, gfx, S, report, sprite_slots_used)
    clear_written(T_END + 1, 0)
    S.add(T_END + 1, OP["END"])                   # after the last scene's clears, on the title's first frame
    thunder(cap, S)

    # ---- write ----
    write(out, gfx, S, report, text_pal0)
    if preview:
        import intro_preview
        intro_preview.run(cap, gfx, S, preview, out)


def skyline_art(png, arts, colour_of, n_id, report):
    """scene D's band replaced by SKYLINE: every pixel of the band's lines (the rows its art draws in a colour
    not black) takes the skyline's at the same place in the band, one map state; keys are the skyline's
    4-bit colours (numbered from $10000), the same in every identity state (the scene fades by brightness)"""
    from PIL import Image
    im = Image.open(png).convert("RGB")
    lo, hi = SKYLINE["loop"]
    black = tuple([0] * len(next(iter(colour_of.values()))))
    rows = sorted({y for a in arts for (u, y), k in a.items() if colour_of[k] != black})
    cols = sorted({u for a in arts for (u, y) in a})
    y_top = rows[0]
    art, key_of, colour = {}, {}, {}
    for y in rows:
        for u in cols:
            x = SKYLINE["x0"] + u - cols[0]
            while x >= hi:
                x -= hi - lo
            c = q4(im.getpixel((x, SKYLINE["y0"] + y - y_top)))
            k = key_of.setdefault(c, 0x10000 + len(key_of))
            colour[k] = c * n_id
            SYNTH_COLOUR[k] = c
            art[(u, y)] = k
    report.append(f"   the band: lines {rows[0]}-{rows[-1]}, columns {cols[0]}-{cols[-1]} from bonus 2's skyline "
                  f"(x {SKYLINE['x0']}, line {SKYLINE['y0']}): {len(key_of)} colours")
    return [art], sorted(key_of.values()), Counter(art.values()), colour


def make_rect(region, cells, ncols):
    cols = [c for c, r in cells]
    rows = [r for c, r in cells]
    c0, c1, r0, r1 = min(cols), max(cols), min(rows), max(rows)
    lst = []
    for c in range(c0, c1 + 1):
        for r in range(r0, r1 + 1):
            lst.append(cells.get((c, r), (BLANK[region], 0)))
    if c1 >= ncols:
        raise SystemExit(f"{region}: column {c1} outside the tilemap")
    return (region, c0, r0, c1 - c0 + 1, r1 - r0 + 1, lst)


def bars_cel(gfx):
    code = gfx.code("spr", [[0] * 16 for _ in range(16)])
    cel = []
    for y in (0, 208):
        for x in range(0, 384, 16):
            cel.append((x, y, code, BARS_PAL))
    return cel


def circle_layer(cap, sc, ly, arts, st_of, colour_of, black, key_weight, gfx, S, report, model, scene_model,
                 pal_slot_next, slots):
    """E: Maki's room inside FF2's circle window as sprites, cut at the step radii"""
    fa, fb = ly["shown"]
    frames = list(range(fa, fb + 1))
    rad = {}
    for f in frames:
        w = cap.window1(f)
        if w is None:
            rad[f] = 0
            continue
        left, right = w[CIRCLE[1]]
        rad[f] = max(0, (right - left) // 2) if left <= right else 0
    hs = int(cap.regs[min(st_of)][f"bg{ly['bg']}_hs"])
    frames = [f for f in frames if f in st_of]
    steps = CIRCLE_STEPS[:-1] + [max(rad.values())]      # the last step: FF2's full radius
    step_of = {f: max([i for i, r in enumerate(steps) if r <= rad[f]], default=-1) for f in frames}
    combos = sorted({(step_of[f], st_of[f]) for f in frames if step_of[f] >= 0})
    cels_px = []
    for step, st in combos:
        R = steps[step]
        art = arts[st]
        px = {}
        for X in range(384):
            x = (2 * X) // 3
            for y in range(*BAND):
                if (x - CIRCLE[0]) ** 2 + (y - CIRCLE[1]) ** 2 > R * R:
                    continue
                k = art.get((hs + x, y))
                if k is None:
                    continue
                px[(X, y)] = colour_of[k]
        cels_px.append(px)
    # pieces on a 16-pixel grid from the full circle's box
    x0 = min(x for p in cels_px for x, y in p) // 16 * 16
    y0 = min(y for p in cels_px for x, y in p)
    placed = [{(x - x0, y - y0): c for (x, y), c in p.items()} for p in cels_px]
    slot0 = pal_slot_next[0]
    cells, pals = fit_layer(gfx, "spr", placed, None, report, f"BG{ly['bg']} {ly['role']} (sprites, "
                            f"{len(combos)} step / mouth cels)", first_pal=slot0, limit=31 - slot0)
    pal_slot_next[0] = slot0 + len(pals)
    bound = bind_palettes(pals, colour_of, key_weight)
    idx = {}
    for ci, c in enumerate(cells):
        cel = [(x0 + cx * 16, y0 + cy * 16, code, pal) for (cx, cy), (code, pal) in sorted(c.items())]
        S.cels.append(cel)
        idx[combos[ci]] = len(S.cels) - 1
    report.append(f"   circle cels: {[len(S.cels[i]) for i in idx.values()]} sprites; radius steps at frames "
                  + ", ".join(f"{r}: {min((f for f in frames if step_of[f] >= i), default='-')}"
                              for i, r in enumerate(steps)))
    cg = cap.state(frames[0])[1]
    for i, keys_ in enumerate(bound):
        S.add(sc["t0"], OP["PAL"], 0 * 32 + slot0 + i, S.pal(pal_words(cg, keys_)))
    last = None
    for f in frames:
        c = idx.get((step_of[f], st_of[f]), 0xFFFF)
        if c != last:
            S.add(f, OP["SPR"], 1, c)
            last = c
    slots.add(1)


def flames(cap, sc, gfx, S, report, slots):
    """F: the eye flames, FF2's sprites every frame (cel, x, palette), opaque"""
    a, b = sc["flames"]
    shapes, last, pal_last = {}, None, None
    # the title draws FF2's flame 2 TITLE2_X pixels right of FF2's place (its logo centred): the
    # flames move that far too while they move together (FLAMES_MEET), so the title's continues them
    title_dx = int(re.search(r"#define TITLE2_X (\d+)", open(os.path.join(sc["assets"], "title2_assets.h")).read()).group(1))

    def shift(f):
        m0, m1 = FLAMES_MEET
        return 0 if f < m0 else title_dx if f >= m1 else round(title_dx * (f - m0) / (m1 - m0))
    for f in range(a, b + 1):
        r = cap.regs[f]
        vram, cg, oam = cap.state(f)
        ents = [e for e in oam_entries(oam, int(r["objmode"])) if -16 < e["x"] < 256 and e["y"] < 224]
        cel = []
        pal = None
        for e in ents:
            # one 16 x 16 entry drawn into a screen row, widened there (its column parity kept)
            pens = {}
            for ty in range(e["h"] // 8):
                for tx in range(e["w"] // 8):
                    t = e["tile"]
                    nn = (t & 0x100) | ((((t >> 4) + ty) & 0x0F) << 4) | (((t & 0x0F) + tx) & 0x0F)
                    word = int(r["objbase"]) + (nn & 0xFF) * 16 + (int(r["objoff"]) if nn & 0x100 else 0)
                    rows = decode_tile(vram, (word * 2) & 0xFFFF, 4)
                    dx = (e["w"] // 8 - 1 - tx) if e["hf"] else tx
                    dy = (e["h"] // 8 - 1 - ty) if e["vf"] else ty
                    for yy in range(8):
                        for xx in range(8):
                            c = rows[7 - yy if e["vf"] else yy][7 - xx if e["hf"] else xx]
                            if c:
                                pens[(e["x"] + dx * 8 + xx, e["y"] + 1 + dy * 8 + yy)] = c
            if not pens:
                continue
            pal = e["pal"]
            wide = {}
            xs = [x for x, y in pens]
            for X in range((min(xs) * 3) // 2, ((max(xs) + 1) * 3) // 2 + 1):
                for (x, y), c in pens.items():
                    if x == (2 * X) // 3:
                        wide[(X, y)] = c
            X0, Y0 = min(x for x, y in wide), min(y for x, y in wide)
            key = tuple(sorted(((x - X0, y - Y0), c) for (x, y), c in wide.items()))
            if key not in shapes:
                pieces = []
                w = max(x for (x, y), c in key) + 1
                h = max(y for (x, y), c in key) + 1
                d = dict(key)
                for by in range(0, h, 16):
                    for bx in range(0, w, 16):
                        p = [[(d[(bx + i, by + j)] - 1) if (bx + i, by + j) in d else 15 for i in range(16)] for j in range(16)]
                        if any(v != 15 for rr in p for v in rr):
                            pieces.append((bx, by, gfx.code("spr", p)))
                shapes[key] = pieces
            for bx, by, code in shapes[key]:
                cel.append((X0 + bx + shift(f), Y0 + by, code, 0))
        cel = tuple(cel)
        if cel != last:
            if cel:
                S.cels.append(list(cel))
                S.add(f, OP["SPR"], 2, len(S.cels) - 1)
            else:
                S.add(f, OP["SPR"], 2, 0xFFFF)
            last = cel
        if pal is not None:
            w = [cps_colour(q4(snes_rgb(cg, 128 + pal * 16 + i))) for i in range(1, 16)] + [0]
            if w != pal_last:
                S.add(f, OP["PAL"], 0, S.pal(w))
                pal_last = w
    slots.add(2)
    report.append(f"  eye flames: {len(shapes)} cel shapes, {sum(len(p) for p in shapes.values())} pieces, "
                  f"frames {a}-{b}")


_glyph = {}


def text_layer(cap, sc, gfx, S, report, written, live, pal0):
    """FF2's BG3 map mirrored into scroll1 (rows r and r + 32): the cells whose CPS-1 cell
    (code, attribute) changes, written on the frame FF2 changes them"""
    t0, t1 = sc["t0"], sc["t1"]
    shown = {}                                     # (row, column) -> the CPS-1 cell written (blank when absent)
    pal_of = {}
    cells_n = 0
    lastvs, lastw = None, {}
    first_text = None
    blank_cell = (BLANK["sc1"], 0)
    for f in range(t0 + 1, t1 + 1):
        r = cap.regs[f]
        vram, cg, _ = cap.state(f)
        m, chw = int(r["bg3_map"]) * 2, int(r["bg3_chr"])
        changes = []
        for row in range(32):
            for col in range(32):
                a = (m + (row * 32 + col) * 2) & 0xFFFF
                e = vram[a] | (vram[a + 1] << 8)
                pens = tile_pens(vram, (chw * 2 + (e & 0x3FF) * 16) & 0xFFFF, 2)
                if not any(c for rr in pens for c in rr):
                    cell = blank_cell
                else:
                    gk = tuple(tuple(rr) for rr in pens)
                    if gk not in _glyph:
                        _glyph[gk] = gfx.code("sc1", [[15 if c == 0 else c for c in rr] for rr in pens])
                    p = (e >> 10) & 7
                    if p not in pal_of:
                        pal_of[p] = pal0 + len(pal_of)
                    cell = (_glyph[gk], pal_of[p] | ((e >> 14) & 1) << 5 | ((e >> 15) & 1) << 6)
                    if first_text is None:
                        first_text = f
                if shown.get((row, col), blank_cell) != cell:
                    changes.append((row, col) + cell)
                    shown[(row, col)] = cell
        for i in range(0, len(changes), 255):
            part = changes[i:i + 255]
            S.add(f, OP["TEXT"], len(part), len(S.text))
            S.text.extend(part)
            cells_n += len(part)
            for row, col, code, _ in part:
                for rr in (row, row + 32):
                    written["sc1"].add((col + TEXT_COL0, rr))
                    if code == BLANK["sc1"]:
                        live["sc1"].discard((col + TEXT_COL0, rr))
                    else:
                        live["sc1"].add((col + TEXT_COL0, rr))
        vs = int(r["bg3_vs"])
        if vs != lastvs:
            S.add(f, OP["SY"], 1, (vs - 15) & 0x1FF)
            lastvs = vs
        for p, slot in pal_of.items():
            w = [0] + [cps_colour(q4(snes_rgb(cg, p * 4 + i))) for i in range(1, 4)] + [0] * 12
            if lastw.get(p) != w:
                S.add(f, OP["PAL"], 1 * 32 + slot, S.pal(w))
                lastw[p] = w
    report.append(f"  text: {cells_n} cell writes, first text frame {first_text}, FF2 BG3 palettes "
                  f"{sorted(pal_of)} -> scroll1 {sorted(pal_of.values())}; glyph cells so far {len(_glyph)}")


def thunder(cap, S):
    """C: the thunder sound on each flash (the silhouette's palette lit after dark)"""
    sc = SCENES[3]
    lay = sc["layers"][0]
    dark = None
    for f in range(lay["shown"][0], lay["shown"][1] + 1):
        cg = cap.state(f)[1]
        lit = any(snes_rgb(cg, k) != (0, 0, 0) for k in range(32, 48))
        if lit and dark:
            S.add(f, OP["SOUND"], THUNDER)
        dark = not lit


def write(out, gfx, S, report, text_pal0):
    ev = sorted(S.ev, key=lambda e: (e[0], e[1]))
    end = {}
    for reg in gfx.next:                           # --floor <code> or +<n> (n codes past the region's own end)
        f = FLOOR.get(reg, "0")
        end[reg] = gfx.next[reg] + int(f[1:], 0) if f.startswith("+") else max(gfx.next[reg], int(f, 0))
    for reg in ("spr", "sc2"):                     # the codes a floor holds: blank tiles (all pens 15)
        for code in range(gfx.next[reg], end[reg]):
            BOARD.put(gfx.gfx, reg, code, bytes(encode_16([[15] * 16 for _ in range(16)])))
    for reg in ("sc1", "sc3"):
        if end[reg] != gfx.next[reg]:
            raise SystemExit(f"--floor {reg}: not supported")
    open(os.path.join(out, "gfx.bin"), "wb").write(gfx.gfx)
    cells = []
    rect_rows = []
    for region, c0, r0, w, h, lst in S.rects:
        if lst is None:
            first = 0xFFFF
        else:
            first = len(cells) // 2
            for code, attr in lst:
                cells += [code, attr]
        rect_rows.append((REGION_ID[region], c0, r0, w, h, first))
    pcells, pfirst = [], []
    for lst in S.patches:
        pfirst.append(len(pcells))
        pcells.extend(lst)
    pfirst.append(len(pcells))
    pieces, cfirst = [], []
    for c in S.cels:
        cfirst.append(len(pieces))
        pieces.extend(c)
    cfirst.append(len(pieces))
    sc1_pals = max([a & 31 for t, _, op, a, b in ev if op == OP["PAL"] and a >> 5 == 1] + [text_pal0 - 1]) + 1
    H = ["/* Generated by tools/convert/build_intro.py from your own FF2 captures. */",
         "#ifndef INTRO_ASSETS_H", "#define INTRO_ASSETS_H",
         "typedef struct { unsigned short t; unsigned char op, a; unsigned short b; } IntroEv;",
         "enum { " + ", ".join(f"IOP_{k} = {i}" for i, k in enumerate(OPS)) + " };",
         f"#define INTRO_T0 {T0}            /* FF2 frames of the script: CAPCOM's set-up */",
         f"#define INTRO_T_END {T_END}       /* the story's last frame; the title's script starts at {T_END + 1} */",
         f"#define INTRO_EVS {len(ev)}",
         "extern const IntroEv intro_ev[INTRO_EVS];",
         "typedef struct { unsigned char region, col, row, w, h, pad; unsigned short first; } IntroRect;   /* first: cell pair index, 0xFFFF blank */",
         f"extern const IntroRect intro_rect[{len(rect_rows)}];",
         f"extern const unsigned short intro_cells[{max(1, len(cells))}];",
         "typedef struct { unsigned char region, col, row, pad; unsigned short code, attr; } IntroCell;",
         f"extern const unsigned short intro_patch_first[{len(pfirst)}];",
         f"extern const IntroCell intro_patch[{max(1, len(pcells))}];",
         f"#define INTRO_PALS {len(S.pals)}",
         "extern const unsigned short intro_pal[INTRO_PALS][16];",
         "typedef struct { unsigned char page, slot, n, pad; unsigned short colour, sepia; } IntroSepia;",
         f"extern const IntroSepia intro_sepia[{max(1, len(S.sepia))}];",
         "typedef struct { short x, y; unsigned short code, attr; } IntroPiece;",
         f"#define INTRO_CELS {len(S.cels)}",
         "extern const unsigned short intro_cel_first[INTRO_CELS + 1];",
         f"extern const IntroPiece intro_piece[{max(1, len(pieces))}];",
         "typedef struct { unsigned char row, col; unsigned short code, attr; } IntroText;   /* FF2 BG3 row / column */",
         f"extern const IntroText intro_text[{len(S.text)}];",
         f"#define INTRO_TEXT_COL0 {TEXT_COL0}",
         f"#define INTRO_SC1_PAL0 {text_pal0}",
         f"#define INTRO_SC1_PAL_END {sc1_pals}",
         f"#define INTRO_BARS_PAL {BARS_PAL}",
         f"#define INTRO_SCENES {len(SCENES)}",
         f"extern const unsigned short intro_scene_t0[INTRO_SCENES];",
         "extern const unsigned short intro_cut_first[INTRO_SCENES + 1];   /* a cut in scene k: intro_cut[first[k]..first[k + 1]] */",
         "extern const unsigned short intro_cut[];",
         f"#define INTRO_SPR_END 0x{end['spr']:04x}", f"#define INTRO_SC2_END 0x{end['sc2']:04x}",
         f"#define INTRO_SC3_END 0x{end['sc3']:04x}", f"#define INTRO_SC1_END 0x{end['sc1']:04x}",
         "#endif"]
    C = ["/* Generated by tools/convert/build_intro.py from your own FF2 captures. */", '#include "intro_assets.h"']
    C.append("const IntroEv intro_ev[INTRO_EVS] = {")
    for i in range(0, len(ev), 6):
        C.append("    " + " ".join(f"{{ {t}, {op}, {a}, {b} }}," for t, _, op, a, b in ev[i:i + 6]))
    C.append("};")
    C.append(f"const IntroRect intro_rect[{len(rect_rows)}] = {{")
    for row in rect_rows:
        C.append(f"    {{ {row[0]}, {row[1]}, {row[2]}, {row[3]}, {row[4]}, 0, {row[5]} }},")
    C.append("};")
    C.append(f"const unsigned short intro_cells[{max(1, len(cells))}] = {{")
    for i in range(0, max(1, len(cells)), 16):
        C.append("    " + ", ".join(f"0x{w:04x}" for w in (cells[i:i + 16] or [0])) + ",")
    C.append("};")
    C.append(f"const unsigned short intro_patch_first[{len(pfirst)}] = {{" + ", ".join(str(v) for v in pfirst) + "};")
    C.append(f"const IntroCell intro_patch[{max(1, len(pcells))}] = {{" +
             ", ".join(f"{{ {REGION_ID[g]}, {c}, {r}, 0, 0x{code:04x}, {a} }}" for g, c, r, code, a in pcells or
                       [("sc1", 0, 0, 0, 0)]) + "};")
    C.append("const unsigned short intro_pal[INTRO_PALS][16] = {")
    for p in S.pals:
        C.append("    {" + ", ".join(f"0x{w:04x}" for w in p) + "},")
    C.append("};")
    C.append(f"const IntroSepia intro_sepia[{max(1, len(S.sepia))}] = {{" +
             ", ".join(f"{{ {a}, {b}, {c}, 0, {d}, {e} }}" for a, b, c, d, e in S.sepia or [(0, 0, 0, 0, 0)]) + "};")
    C.append("const unsigned short intro_cel_first[INTRO_CELS + 1] = {" + ", ".join(str(v) for v in cfirst) + "};")
    C.append(f"const IntroPiece intro_piece[{max(1, len(pieces))}] = {{")
    for i in range(0, len(pieces), 6):
        C.append("    " + " ".join(f"{{ {x}, {y}, 0x{c:04x}, {a} }}," for x, y, c, a in pieces[i:i + 6]))
    C.append("};")
    C.append(f"const IntroText intro_text[{len(S.text)}] = {{")
    for i in range(0, len(S.text), 8):
        C.append("    " + " ".join(f"{{ {r}, {c}, 0x{code:04x}, {a} }}," for r, c, code, a in S.text[i:i + 8]))
    C.append("};")
    C.append("const unsigned short intro_scene_t0[INTRO_SCENES] = {" + ", ".join(str(s["t0"]) for s in SCENES) + "};")
    cf, cl = [], []
    for c in S.cut:
        cf.append(len(cl))
        cl.extend(c)
    cf.append(len(cl))
    C.append("const unsigned short intro_cut_first[INTRO_SCENES + 1] = {" + ", ".join(str(v) for v in cf) + "};")
    C.append(f"const unsigned short intro_cut[{max(1, len(cl))}] = {{" + ", ".join(str(v) for v in cl or [0]) + "};")
    open(os.path.join(out, "intro_assets.h"), "w").write("\n".join(H) + "\n")
    open(os.path.join(out, "intro_assets.c"), "w").write("\n".join(C) + "\n")
    report.append("== totals")
    for reg in ("sc3", "sc2", "spr", "sc1"):
        last = {"spr": SPR_LAST, "sc2": SC2_LAST, "sc3": SC3_LAST, "sc1": SC1_LAST}[reg]
        report.append(f"   {reg}: 0x{gfx.first[reg]:04x}-0x{gfx.next[reg] - 1:04x} ({gfx.used(reg)} codes), "
                      f"{last - end[reg] + 1} left"
                      + (f" (end held at 0x{end[reg]:04x} by --floor)" if end[reg] != gfx.next[reg] else ""))
    report.append(f"   events {len(ev)}, rectangles {len(rect_rows)} ({len(cells) // 2} cells), patches {len(S.patches)} "
                  f"({len(pcells)} cells), palettes {len(S.pals)}, sprite cels {len(S.cels)} ({len(pieces)} pieces), "
                  f"text cells {len(S.text)}; scroll1 palettes {text_pal0}-{sc1_pals - 1}")
    rom = len(ev) * 6 + len(rect_rows) * 8 + len(cells) * 2 + len(pcells) * 8 + len(S.pals) * 32 + len(pieces) * 8 + len(S.text) * 6
    report.append(f"   data about {rom} bytes of program ROM")
    open(os.path.join(out, "intro.log"), "w").write("\n".join(report) + "\n")
    print("\n".join(report))


if __name__ == "__main__":
    main()
