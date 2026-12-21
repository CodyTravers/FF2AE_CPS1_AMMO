"""FF2's continue screen art (docs/re/continue.md), as pictures for build_continue.py and
build_cont_water.py, from the screens of tools/rombuild/recorded/d_continue.tsv built from the ROM.

The picture (FF2 $80:E006): BG1 holds the wall and the bodies, one 160 x 128
picture per scene at screen (48, 32): the three one-player pictures (scenes
m, h, c) and six two-player ones (mh, hm, cm, mc, hc, ch: player 1 left). The
wall is drawn with a few 8 x 8 tiles in BG palette 7 (plain bricks $C4 / $C5,
marked bricks $D3 / $D4, $E3 / $E4, some flipped); every other cell is a
figure's. A figure cell holds wall pixels around the body: they are the
pixels equal to the best matching wall tile (of those tiles, any flip), so
the figure is cut out of the wall and the wall becomes a layer of its own.

The heads are sprites (palettes 4 and 5): per character one set of cels at
any side; the waterfalls sprites in palette 6 (a 32 x 40 unit repeated down
from the water line, a splash at its foot, three tile frames, six palettes in
turn); the water BG2; the text BG3 (FF2's continue font).

use_rom(rom, table) selects the screens built from the ROM (tools/rombuild/d_screens.py,
tools/rombuild/recorded/d_continue.tsv): every Cap then serves the table's screens '<capture name>/f<rel>', and
head_cels draws the cels from the ROM (head_cels_rom). Without use_rom, Cap and head_cels read the Mesen
recordings captures/cont_* (tools/rombuild/d_recorded.py writes and checks d_continue.tsv that way).
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from PIL import Image  # noqa: E402
from snes_ppu import decode_tile, draw_sprite, layer_params, oam_entries, palette, render_bg, window  # noqa: E402
import csv  # noqa: E402

LETTER = "mhc"
NAMES = ("Maki", "Haggar", "Carlos")
WALL_TILES = (0xC4, 0xC5, 0xD3, 0xD4, 0xE3, 0xE4)
WALL_PAL = 7
PIC_X, PIC_Y, PIC_W, PIC_H = 48, 32, 160, 128     # the picture on FF2's screen
SCENE_REL = {1: 220, 2: 360}                       # dump frames of cont_scene_* (one, two players)
# each figure (character, side) from a two-player picture where the other
# figure keeps out of its half (Haggar's raised fist reaches over the middle)
CANON = {(0, "L"): "mc", (1, "R"): "mh", (1, "L"): "hm", (0, "R"): "cm", (2, "L"): "cm", (2, "R"): "mc"}


SOURCE = None        # (rom, d_screens.Table): the recordings' stand-ins built from the ROM (use_rom)


def use_rom(rom, table):
    global SOURCE
    SOURCE = (rom, table)


class Cap:
    def __init__(self, root, name):
        self.d = os.path.join(root, "cont_" + name)
        self.name = name
        self._regs = None

    def regs(self):
        if self._regs is None:
            if SOURCE:
                t = SOURCE[1]
                self._regs = {int(n.split("/f")[1]): t.regs(n) for n in t.names(self.name)}
            else:
                with open(os.path.join(self.d, "video", "regs.tsv")) as f:
                    self._regs = {int(r["rel"]): r for r in csv.DictReader(f, delimiter="\t")}
        return self._regs

    def rels(self):
        return sorted(self.regs())

    def dump(self, rel):
        if SOURCE:
            vram, cg, oam, _ = SOURCE[1].dump(SOURCE[0], "%s/f%06d" % (self.name, rel))
            return vram, cg, oam, self.regs()[rel]
        p = os.path.join(self.d, "video", "f%06d" % rel)
        vram, cg, oam = (open(p + ext, "rb").read() for ext in (".vram", ".cgram", ".oam"))
        return vram, cg, oam, self.regs()[rel]


def bg_cells(vram, R, layer, x0, y0, cols, rows):
    """the tilemap words of a screen region (8 x 8 cells from screen x0, y0)"""
    q = layer_params(R, layer)
    tw = 64 if q["double_w"] else 32
    out = []
    for cy in range(rows):
        row = []
        for cx in range(cols):
            sx = (q["hs"] + x0 + cx * 8) % (tw * 8)
            sy = (q["vs"] + 1 + y0 + cy * 8) % 256
            tx, ty = sx // 8, sy // 8
            a = ((q["map_word"] + (tx // 32) * 0x400 + (ty % 32) * 32 + (tx % 32)) * 2) & 0xFFFF
            row.append(vram[a] | (vram[a + 1] << 8))
        out.append(row)
    return out


def cell_pixels(vram, cg, chr_word, word, bpp=4):
    """an 8 x 8 cell as rows of RGBA (pen 0 transparent)"""
    pal = palette(cg)
    rows = decode_tile(vram, (chr_word * 2 + (word & 0x3FF) * 8 * bpp) & 0xFFFF, bpp)
    if word & 0x8000:
        rows = rows[::-1]
    if word & 0x4000:
        rows = [r[::-1] for r in rows]
    base = ((word >> 10) & 7) * (1 << bpp)
    return [[pal[base + c] + (255,) if c else (0, 0, 0, 0) for c in r] for r in rows]


class Scene:
    """one picture: cells (20 x 16 BG1 words), pixels (160 x 128 RGBA), the
    figure layer (wall pixels transparent), the wall layer (figure cells
    empty), the pixels' FF2 BG palettes, the head sprites"""

    def __init__(self, root, name):
        self.name = name
        cap = Cap(root, "scene_" + name)
        self.d = cap.d
        self.rel = SCENE_REL[1 if len(name) == 1 else 2]
        vram, cg, oam, R = cap.dump(self.rel)
        q = layer_params(R, 0)
        self.cells = bg_cells(vram, R, 0, PIC_X, PIC_Y, 20, 16)
        self.pic = Image.new("RGBA", (PIC_W, PIC_H), (0, 0, 0, 0))
        self.fig = Image.new("RGBA", (PIC_W, PIC_H), (0, 0, 0, 0))
        self.wall = Image.new("RGBA", (PIC_W, PIC_H), (0, 0, 0, 0))
        self.palno = [[-1] * PIC_W for _ in range(PIC_H)]
        pp, fp, wp = self.pic.load(), self.fig.load(), self.wall.load()
        wall_variants = []
        for t in WALL_TILES:
            for fl in (0, 0x4000, 0x8000, 0xC000):
                wall_variants.append(cell_pixels(vram, cg, q["chr_word"], t | (WALL_PAL << 10) | fl))
        self.wall_px_removed = 0
        for cy in range(16):
            for cx in range(20):
                w = self.cells[cy][cx]
                px = cell_pixels(vram, cg, q["chr_word"], w)
                is_wall = (w & 0x3FF) in WALL_TILES and ((w >> 10) & 7) == WALL_PAL
                best = None
                if not is_wall:
                    best = max(wall_variants, key=lambda v: sum(px[y][x] == v[y][x] for y in range(8) for x in range(8)))
                for y in range(8):
                    for x in range(8):
                        X, Y = cx * 8 + x, cy * 8 + y
                        c = px[y][x]
                        pp[X, Y] = c
                        if c[3]:
                            self.palno[Y][X] = (w >> 10) & 7
                        if is_wall:
                            wp[X, Y] = c
                        elif best is not None and c == best[y][x]:
                            self.wall_px_removed += 1
                        else:
                            fp[X, Y] = c
        # wall marks drawn with other tiles (the marked bricks round the figures):
        # parts of the figure layer in the wall's colours only that touch no other
        # colour of it go to the wall too
        wall_cols = {wp[x, y] for y in range(PIC_H) for x in range(PIC_W) if wp[x, y][3]}
        seen = set()
        for y in range(PIC_H):
            for x in range(PIC_W):
                if (x, y) in seen or not fp[x, y][3] or fp[x, y] not in wall_cols:
                    continue
                part, todo, touch = [], [(x, y)], False
                seen.add((x, y))
                while todo:
                    p = todo.pop()
                    part.append(p)
                    for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                        q = (p[0] + dx, p[1] + dy)
                        if not (0 <= q[0] < PIC_W and 0 <= q[1] < PIC_H) or not fp[q][3]:
                            continue
                        if fp[q] not in wall_cols:
                            touch = True
                        elif q not in seen:
                            seen.add(q)
                            todo.append(q)
                if not touch:
                    for p in part:
                        wp[p] = fp[p]
                        fp[p] = (0, 0, 0, 0)
                        self.wall_px_removed += 1
        # the heads: sprite palettes 4 (player 1's) and 5
        self.heads = {}
        for pal in (4, 5):
            es = [e for e in oam_entries(oam, int(R["oamMode"])) if e["pal"] == pal and e["x"] > -40 and e["y"] < 224]
            if es:
                x0 = min(e["x"] for e in es)
                y0 = min(e["y"] for e in es)
                self.heads[pal] = (x0 - PIC_X, y0 + 1 - PIC_Y)
        self.vram, self.cg, self.R = vram, cg, R

    def figure(self, side):
        """a figure's layer and its head position: side None (one-player picture), "L" or "R" """
        if side is None:
            return self.fig.copy(), self.heads.get(4)
        x0 = 0 if side == "L" else 80
        img = Image.new("RGBA", (80, PIC_H), (0, 0, 0, 0))
        img.paste(self.fig.crop((x0, 0, x0 + 80, PIC_H)), (0, 0))
        hx, hy = self.heads[4 if side == "L" else 5]
        return img, (hx - x0, hy)


def figures(root):
    """the nine figure arts: (character, "L" / "R") from CANON and (character, None) the
    one-player pictures; each (image, head position, scene)"""
    out = {}
    scenes = {}
    for (ch, side), name in CANON.items():
        if name not in scenes:
            scenes[name] = Scene(root, name)
        img, head = scenes[name].figure(side)
        out[(ch, side)] = (img, head, scenes[name])
    for ch in range(3):
        s = Scene(root, LETTER[ch])
        scenes[LETTER[ch]] = s
        img, head = s.figure(None)
        out[(ch, None)] = (img, head, s)
    return out, scenes


# ---- sprites ----

def sprite_pens(e, vram, base_word, offset_word=0x1000):
    """an OAM entry's pens {(x, y): pen} at its screen position (pen 0 left out)"""
    out = {}
    for ty in range(e["h"] // 8):
        for tx in range(e["w"] // 8):
            t = e["tile"]
            n = (t & 0x100) | ((((t >> 4) + ty) & 0x0F) << 4) | (((t & 0x0F) + tx) & 0x0F)
            word = base_word + (n & 0xFF) * 16 + (offset_word if n & 0x100 else 0)
            rows = decode_tile(vram, word * 2, 4)
            dx = (e["w"] // 8 - 1 - tx) if e["hf"] else tx
            dy = (e["h"] // 8 - 1 - ty) if e["vf"] else ty
            for y in range(8):
                for x in range(8):
                    c = rows[7 - y if e["vf"] else y][7 - x if e["hf"] else x]
                    if c:
                        out[(e["x"] + dx * 8 + x, ((e["y"] + dy * 8 + y + 1) & 0xFF))] = c
    return out


def obj_palette(cg, pal):
    p = palette(cg)
    return [p[128 + pal * 16 + i] for i in range(16)]


def on_screen(oam, R, pal, x0=-40, x1=256):
    return [e for e in oam_entries(oam, int(R["oamMode"])) if e["pal"] == pal and x0 < e["x"] < x1 and e["y"] < 224]


# ---- the heads (FF2 $83:D9B5: per character the idle and the relief animation) ----

HEAD_ANIMS = 0x83D9B5
# the captures with a character's head: count-down dumps (heads in sprite palette 4),
# and a continue (Start at `press`) dumped often enough for the relief animation
HEAD_CAPS = {0: ("1p", "1p_start", 500), 1: ("1p_haggar", "1p_haggar_start", 300), 2: ("1p_carlos", "1p_carlos_start", 300)}


def anim_records(rom, addr):
    """FF2 animation records from addr: [(frame entry, duration, flags)] to the first
    jump, and the index the jump goes to (the hold or loop start)"""
    def lo(a):
        return ((a >> 16) & 0x7F) * 0x8000 + (a & 0xFFFF) - 0x8000
    recs, a, starts = [], addr, {}
    while True:
        o = lo(a)
        frame, dur = rom[o] | (rom[o + 1] << 8), rom[o + 2]
        if dur == 0:
            return recs, starts[0x830000 | frame]
        starts[a] = len(recs)
        recs.append((frame, dur, rom[o + 3]))
        a += 4


def frame_layout(rom, entry):
    """a head frame entry's pieces: [(dx, dy, size)] (FF2 $83 frame entry, pieces in bank $84)"""
    def lo(a):
        return ((a >> 16) & 0x7F) * 0x8000 + (a & 0xFFFF) - 0x8000

    def s8(v):
        return v - 256 if v >= 128 else v
    o = lo(0x830000 | entry)
    dx, dy = s8(rom[o + 3]), s8(rom[o + 4])
    pl = rom[o + 5] | (rom[o + 6] << 8) | (rom[o + 7] << 16)
    out = []
    for i in range(rom[lo(pl)]):
        p = lo(pl) + 1 + i * 4
        word = rom[p] | (rom[p + 1] << 8)
        out.append((dx + ((rom[p + 2] + 16) & 0xFF) - 16, dy + ((rom[p + 3] + 16) & 0xFF) - 16, 32 if word & 0x8000 else 16))
    return out


def head_timeline(cap, rels, pal=4):
    """per dump: (rel, the head's pens relative to the frame's origin, layout key, origin, colours)"""
    out = []
    for rel in rels:
        if rel not in cap.regs():
            continue
        vram, cg, oam, R = cap.dump(rel)
        es = on_screen(oam, R, pal)
        if not es:
            continue
        pens = {}
        for e in reversed(es):
            pens.update(sprite_pens(e, vram, int(R["oamBase"])))
        lay = tuple(sorted((e["x"], e["y"] + 1, e["w"]) for e in es))
        out.append((rel, pens, lay, obj_palette(cg, pal)))
    return out


def match_layout(lay, layout):
    """the origin that puts a frame entry's pieces where the dump's are, or None"""
    a = sorted(lay)
    b = sorted(layout)
    if len(a) != len(b):
        return None
    for (x, y, w) in a:
        if w != b[0][2]:
            continue
        ox, oy = x - b[0][0], y - b[0][1]
        if sorted((dx + ox, dy + oy, s) for dx, dy, s in b) == a:
            return ox, oy
    return None


HEAD_GFX = 0x99B400          # the heads' graphics base (their pieces' tile ids count from it)
HEAD_PALS = 0x83DA2B         # FF2 palette id per character (sprite palettes 4 / 5)


def head_cels_rom(rom, ch):
    """head_cels from the ROM: each record's frame entry drawn from its pieces (build_sandbox_assets.frame_pixels,
    graphics HEAD_GFX), the colours FF2's palette id HEAD_PALS[ch]; the image of a record as the table's
    headimg rows give it"""
    sys.path.insert(0, os.path.join(HERE, "..", "re"))
    from build_sandbox_assets import frame_pixels
    from ff2_sprites import Rom
    lo = lambda a: ((a >> 16) & 0x7F) * 0x8000 + (a & 0xFFFF) - 0x8000  # noqa: E731
    r = Rom.__new__(Rom)
    r.b = rom
    t = lo(HEAD_ANIMS + ch * 4)
    idle, _ = anim_records(rom, 0x830000 | rom[t] | (rom[t + 1] << 8))
    relief, hold = anim_records(rom, 0x830000 | rom[t + 2] | (rom[t + 3] << 8))
    pid = rom[lo(HEAD_PALS + ch)]
    cols = palette(rom[lo(0x83F560 + 32 * pid):lo(0x83F560 + 32 * pid) + 32] + bytes(480))[:16]
    shown = {(c, f): g for c, f, g in SOURCE[1].rows.get("headimg", ())}
    cels = {}
    for f, d, fl in idle + relief[:hold + 1]:
        src, _, _ = frame_pixels(r, r.off(HEAD_GFX), 0x830000 | shown.get((ch, f), f))
        cels[f] = (dict(sorted(src.items())), cols)
    return cels, idle, relief, hold


def head_cels(rom, root, ch):
    """the character's head cels: {frame entry: (pens {(dx, dy): pen} from the origin,
    colours)}, the idle and relief records"""
    if SOURCE:
        return head_cels_rom(rom, ch)
    lo = lambda a: ((a >> 16) & 0x7F) * 0x8000 + (a & 0xFFFF) - 0x8000  # noqa: E731
    t = lo(HEAD_ANIMS + ch * 4)
    idle_at, relief_at = 0x830000 | rom[t] | (rom[t + 1] << 8), 0x830000 | rom[t + 2] | (rom[t + 3] << 8)
    idle, _ = anim_records(rom, idle_at)
    relief, hold = anim_records(rom, relief_at)
    count_cap, cont_cap, press = HEAD_CAPS[ch]
    cels = {}

    def key(pens, origin):
        return tuple(sorted(((x - origin[0], y - origin[1]), c) for (x, y), c in pens.items()))

    def runs(tl, entries):
        """the timeline as runs of (image key, frame entry candidates)"""
        out = []
        for rel, pens, lay, cols in tl:
            cands = []
            for f in entries:
                o = match_layout(lay, frame_layout(rom, f))
                if o is not None:
                    cands.append((f, key(pens, o), cols))
            k = tuple(sorted({c[1] for c in cands}))
            if out and out[-1][0] == k:
                out[-1][3] = rel
            else:
                out.append([k, cands, rel, rel])
        # a frame between two others in a dump of every frame is the upload half done
        keep = [r for i, r in enumerate(out)
                if not (r[2] == r[3] and 0 < i < len(out) - 1 and out[i + 1][2] == r[3] + 1 and out[i - 1][3] == r[2] - 1)]
        merged = []
        for r in keep:
            if merged and merged[-1][0] == r[0]:
                merged[-1][3] = r[3]
            else:
                merged.append(r)
        return merged
    # the relief: its records in order after the press, the hold last; its first
    # record is an idle cel, shown right before the second (a dump every 8
    # frames may miss its 9 frames: then the run before the second's is it)
    cap = Cap(root, cont_cap)
    tl = head_timeline(cap, [r for r in cap.rels() if press - 16 <= r <= press + 120])
    seq = []
    for f, d, fl in relief[:hold + 1]:
        if not seq or seq[-1] != f:
            seq.append(f)
    rs = runs(tl, set(seq))
    for i in range(1, len(rs) - len(seq) + 2):
        pick = {}
        ok = rs[i - 1][3] >= press + 2                            # the first relief cel shows after the press
        for j, f in enumerate(seq):
            c = [c for c in rs[i - 1 + j][1] if c[0] == f] if ok else []
            if not c:
                ok = False
                break
            img = c[0][1]
            if f in pick and pick[f][0] != img or any(g != f and pick[g][0] == img for g in pick):
                ok = False
                break
            pick[f] = (img, c[0][2])
        if ok:
            cels.update(pick)
            break
    else:
        raise SystemExit(f"{NAMES[ch]}: the relief animation is not in {cont_cap}")
    # the idle cels not in the relief: the other images of the count-down, from the screen's first frame (the
    # idle animation starts at its first record there), each new image to the next record in the idle order
    # (records with the same layout match every image of it); an image of one run only is a cel caught
    # half uploaded
    cap = Cap(root, count_cap)
    tl = head_timeline(cap, [r for r in cap.rels() if r <= 2200])
    known = {v[0] for v in cels.values()}
    rest = [f for f, d, fl in idle if f not in cels]
    idle_runs = runs(tl, list(dict.fromkeys(f for f, d, fl in idle)))
    seen = {}
    for r in idle_runs:
        for img in {c[1] for c in r[1]}:
            seen[img] = seen.get(img, 0) + 1
    for r in idle_runs:
        for f, img, cols in r[1]:
            if img in known or f not in rest or seen[img] < 2:
                continue
            if any(f2 == f for f2 in cels):
                continue
            cels[f] = (img, cols)
            known.add(img)
            rest.remove(f)
            break
    if rest:
        raise SystemExit(f"{NAMES[ch]}: idle cels {[hex(f) for f in rest]} not found")
    return {f: (dict(img), cols) for f, (img, cols) in cels.items()}, idle, relief, hold


def head_origin(rom, scene, pal):
    """the head's frame origin in a scene's picture (FF2 pixels from the picture's top left)"""
    cap = Cap(os.path.dirname(scene.d), "scene_" + scene.name)
    vram, cg, oam, R = cap.dump(scene.rel)
    es = on_screen(oam, R, pal)
    lay = tuple(sorted((e["x"], e["y"] + 1, e["w"]) for e in es))
    for ch in range(3):
        lo = lambda a: ((a >> 16) & 0x7F) * 0x8000 + (a & 0xFFFF) - 0x8000  # noqa: E731
        t = lo(HEAD_ANIMS + ch * 4)
        for at in (rom[t] | (rom[t + 1] << 8), rom[t + 2] | (rom[t + 3] << 8)):
            for f, d, fl in anim_records(rom, 0x830000 | at)[0]:
                o = match_layout(lay, frame_layout(rom, f))
                if o is not None:
                    return o[0] - PIC_X, o[1] - PIC_Y
    raise SystemExit(f"no head frame matches scene {scene.name} palette {pal}")


# ---- the wall: one picture's wall layer, its figure cells filled from the same row ----

def wall_picture(root, name="c"):
    """a 160 x 128 wall (RGBA): scene `name`'s wall cells, each figure cell filled with the
    row's wall cell an even number of cells away (the bricks alternate every cell), from
    the side nearer the picture's edge"""
    s = Scene(root, name)
    img = s.wall.copy()
    px = img.load()
    is_wall = [[(w & 0x3FF) in WALL_TILES and ((w >> 10) & 7) == WALL_PAL for w in row] for row in s.cells]
    for cy in range(16):
        for cx in range(20):
            if is_wall[cy][cx]:
                continue
            step = -2 if cx < 10 else 2
            src = cx + step
            while 0 <= src < 20 and not is_wall[cy][src]:
                src += step
            if not 0 <= src < 20:
                step = -step
                src = cx + step
                while 0 <= src < 20 and not is_wall[cy][src]:
                    src += step
            for y in range(8):
                for x in range(8):
                    px[cx * 8 + x, cy * 8 + y] = px[src * 8 + x, cy * 8 + y]
    return img


# ---- the waterfalls (sprite palette 6) ----

def waterfall(root, cap_name="1p", rels=range(1640, 1760, 2), x0=56):
    """the left waterfall of the one-player picture: the 32 x 40 unit FF2 repeats up from
    the water line (pens) per tile frame, in order; the splash at its foot per cel (32 x 32
    pens, by its tile, in order); the six palettes in turn"""
    cap = Cap(root, cap_name)
    units, splashes, tiles, pals = [], [], [], []
    for rel in rels:
        if rel not in cap.regs():
            continue
        vram, cg, oam, R = cap.dump(rel)
        es = [e for e in on_screen(oam, R, 6) if x0 <= e["x"] < x0 + 32]
        foot = max(e["y"] for e in es if e["w"] == 32)
        col = {}
        for e in reversed(es):
            if e["y"] == foot and e["w"] == 32:
                if e["tile"] not in tiles:
                    tiles.append(e["tile"])
                    sp = [[0] * 32 for _ in range(32)]
                    for (x, y), c in sprite_pens(e, vram, int(R["oamBase"])).items():
                        sp[y - foot - 1][x - x0] = c
                    splashes.append(sp)
                continue
            col.update(sprite_pens(e, vram, int(R["oamBase"])))
        y0 = foot + 1 - 80
        unit = [[col.get((x0 + x, y0 + y), 0) for x in range(32)] for y in range(40)]
        if unit not in units:
            units.append(unit)
        p = obj_palette(cg, 6)
        if p not in pals:
            pals.append(p)
    return units, splashes, pals


# ---- the water (BG2) ----

def water(root, cap_name="1p", rel=2296):
    """the water as pens (160 wide, from its top line) and its palettes, BG2's map rows 4 on"""
    cap = Cap(root, cap_name)
    vram, cg, oam, R = cap.dump(rel)
    q = layer_params(R, 1)
    pal = palette(cg)
    rows = 124
    pens = [[0] * 160 for _ in range(rows)]
    pal_of = [[0] * 160 for _ in range(rows)]
    for cy in range(rows // 8 + 1):
        for cx in range(20):
            a = ((q["map_word"] + (cy + 0) * 32 + cx) * 2) & 0xFFFF
            w = vram[a] | (vram[a + 1] << 8)
            t = decode_tile(vram, (q["chr_word"] * 2 + (w & 0x3FF) * 32) & 0xFFFF, 4)
            if w & 0x8000:
                t = t[::-1]
            if w & 0x4000:
                t = [r[::-1] for r in t]
            for y in range(8):
                Y = cy * 8 + y - 4
                if 0 <= Y < rows:
                    for x in range(8):
                        pens[Y][cx * 8 + x] = t[y][x]
                        pal_of[Y][cx * 8 + x] = (w >> 10) & 7
    cols = [[pal[p * 16 + i] for i in range(16)] for p in range(8)]
    return pens, pal_of, cols


# ---- text (BG3, 2 bpp): FF2's continue font and GAME OVER ----

def bg3_tile(vram, cg, word):
    """an 8 x 8 BG3 cell as rows of (r, g, b) or None (pen 0)"""
    pal = palette(cg)
    rows = decode_tile(vram, (0x4000 * 2 + (word & 0x3FF) * 16) & 0xFFFF, 2)
    base = ((word >> 10) & 7) * 4
    return [[pal[base + c] if c else None for c in r] for r in rows]


def continue_font(root):
    """{character: (top rows, bottom rows)} of FF2's continue font (8 x 16, BG3 palette 1:
    word $2500 | $100 + character - $20, the bottom + $40) for CONTINUE, PLAYER SELECT and
    the digits; {character: 16 x 16 rows} of GAME OVER (BG3 palette 0)"""
    cap = Cap(root, "1p")
    vram, cg, oam, R = cap.dump(1700)
    font = {}
    for ch in "CONTINUEPLAYERSELECT0123456789":
        w = 0x2500 | (0x100 + ord(ch) - 0x20)
        font[ch] = (bg3_tile(vram, cg, w), bg3_tile(vram, cg, w + 0x40))
    vram, cg, oam, R = cap.dump(2500)
    cells = bg_cells(vram, R, 2, 0, 0, 32, 28)
    over = {}
    for i, ch in enumerate("GAME"):
        top, bot = cells[12][7 + 2 * i:9 + 2 * i], cells[13][7 + 2 * i:9 + 2 * i]
        over[ch] = [bg3_tile(vram, cg, w) for w in top] + [bg3_tile(vram, cg, w) for w in bot]
    for i, ch in enumerate("OVER"):
        top, bot = cells[12][17 + 2 * i:19 + 2 * i], cells[13][17 + 2 * i:19 + 2 * i]
        over[ch] = [bg3_tile(vram, cg, w) for w in top] + [bg3_tile(vram, cg, w) for w in bot]
    return font, over


# ---- PLAYER SELECT's portraits (sprites, $83:DA2E) ----

def portraits(root):
    """per character the 32 x 32 portrait's pens and colours (cont_1p_change: Maki, then
    Haggar after the first right, Carlos after the second)"""
    cap = Cap(root, "1p_change")
    out = {}
    for ch, rel in ((0, 216), (1, 296), (2, 352)):
        vram, cg, oam, R = cap.dump(rel)
        es = [e for e in oam_entries(oam, int(R["oamMode"])) if e["w"] == 32 and 0 <= e["x"] < 32 and 24 <= e["y"] < 40]
        e = es[0]
        pens = {(x - e["x"], y - e["y"] - 1): c for (x, y), c in sprite_pens(e, vram, int(R["oamBase"])).items()}
        out[ch] = (pens, obj_palette(cg, e["pal"]))
    return out
