"""FF2's CAPCOM logo and story intro: pictures over time, CPS-1 costs and mock-ups (docs/re/intro.md).

usage: python3 -I mock_intro.py <rom> <out dir> <capture dir>...

  <rom>          rom/ff2.sfc (the intro's text is read from it: $83:DCF4 on)
  <out dir>      out/compare
  <capture dir>  captures/intro_ff2.sh output from power-on (out/ff2_intro/full, out/ff2_intro/full2):
                 regs.tsv, lines.tsv, shots/, video/fNNNNNN.*; a frame is read from the first
                 directory that has it

Reads only the captures and the ROM; never writes the sandbox's assets.

Writes:
  intro_ff2.png       FF2's logo and intro over time, key frames at 4:3, labelled with power-on frames
  intro_mockups.png   the same frames converted the project's way at 4:3: pictures widened 1.5 times
                      (screen pixel X shows FF2 pixel 2X / 3), colours fitted to CPS-1's 4 bits and
                      15-colour blocks, text unwidened (24 columns centred), the SNES-only effects
                      replaced by their CPS-1 substitutes
  intro_mockups/      each converted frame at 384 x 224
  intro_text.png      every text page of the intro in FF2's 8 x 16 intro font, as laid out on CPS-1
  intro_costs.txt     per scene and layer: unique tiles as scroll3 32 x 32, scroll2 / sprite 16 x 16,
                      palettes, pixels changed by the fit; glyphs; the totals against the free code space
"""
import csv
import os
import re
import sys
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from mock_title import at43, cost, q4, widen  # noqa: E402
from snes_ppu import decode_tile, oam_entries, palette, render_bg, window  # noqa: E402
from cps1_gfx import flips  # noqa: E402
from PIL import Image, ImageDraw  # noqa: E402

W43, H43 = 597, 448
BAND = (16, 208)            # lines FF2's HDMA ($82:E46F, register $212C) shows layers on

# scene: frames (FF2 power-on), layers as (BG n, role, the dumps whose maps hold all of its art:
# a list, "all" the scene's, or a frame range); distinct map / tile / BG palette states are costed together
SCENES = [
    dict(key="logo", name="CAPCOM logo", frames=(368, 658),
         layers=[(1, "logo", [524])]),
    dict(key="A", name="Final Fight's ending", frames=(675, 920),
         layers=[(2, "room", [812]), (1, "figures", [812])]),
    dict(key="B", name="the photo, fire and story text", frames=(936, 2188),
         layers=[(1, "photo", [1004]), (2, "fire, 3 map frames", [1500, 1508, 1516])],
         variants={"photo": [(1500, "sepia")]}),
    dict(key="C", name="Mad Gear's leader in the dark", frames=(2188, 2655),
         layers=[(1, "silhouette", [2412])]),
    dict(key="D", name="the gang and story text", frames=(2677, 3727),
         layers=[(2, "green bands", [2860]), (1, "the gang", [2860])]),
    dict(key="E", name="the phone call", frames=(3739, 5786),
         layers=[(1, "Haggar's office, mouth cels", "all"), (2, "Maki's room (in the circle), mouth cels", "all")]),
    dict(key="F", name="Haggar and Maki", frames=(5797, 6612),
         layers=[(2, "Maki on dark blue", (5800, 6360)), (1, "Haggar", (5800, 6360))], sprites=(6367, 6612)),
]

KEY = [  # (frame, label)
    (500, "368-658 CAPCOM (palette fade in / glint / out)"),
    (800, "675-920 A: Final Fight's ending (BG1 + BG2)"),
    (1004, "936-1088 B: the photo in colour"),
    (1300, "1089-1152 sepia; 1154 fire (colour add), text scrolls"),
    (1700, "1157-2085 B: text 1 px / 2 frames, fire 3 maps / 8 frames"),
    (2330, "2264-2448 C: band opens (window HDMA)"),
    (2412, "2403-2515 C: lightning (palette sets), thunder"),
    (2860, "2677-3727 D: the gang over green bands"),
    (3300, "2833-3633 D: story text scrolls"),
    (3800, "3739-5786 E: Haggar on the phone"),
    (4008, "3980-4036 E: Maki's circle opens (window HDMA)"),
    (4300, "3841-5629 E: typed dialogue, mouths move"),
    (5000, "E: Haggar answers (blue text)"),
    (5870, "5829-5955 F: Haggar and Maki slide in"),
    (6100, "F: Maki speaks (typed)"),
    (6432, "6367-6431 F: eyes ignite (sprites, colour add)"),
    (6540, "6494-6525 picture fades, the eye flames stay"),
    (6600, "6578-6609 the flames meet -> title spark 6628"),
]


class Capture:
    def __init__(self, dirs):
        self.dirs = dirs
        self.regs = {}
        self.lines = []
        for d in dirs:
            for r in csv.DictReader(open(os.path.join(d, "regs.tsv")), delimiter="\t"):
                self.regs.setdefault(int(r["frame"]), r)
            for ln in open(os.path.join(d, "lines.tsv")):
                f, s = ln.rstrip("\n").split("\t")
                self.lines.append((int(f), s))
        self.lines.sort()
        self.dumps = sorted({int(n[1:7]) for d in dirs for n in os.listdir(os.path.join(d, "video")) if n.endswith(".vram")})

    def path(self, sub, name):
        for d in self.dirs:
            p = os.path.join(d, sub, name)
            if os.path.exists(p):
                return p
        raise SystemExit(f"no {sub}/{name}")

    def dump(self, f):
        p = self.path("video", f"f{f:06d}.vram")[:-5]
        return tuple(open(p + e, "rb").read() for e in (".vram", ".cgram", ".oam"))

    def dump_at(self, f):
        """the latest dump at or before f (maps and tiles are uploaded only on dumped frames)"""
        return max(d for d in self.dumps if d <= f)

    def shot(self, f):
        return Image.open(self.path("shots", f"f{f:06d}.png")).convert("RGB")

    def line_writes(self, f):
        """{register: [(line, value)]} of the frame's HDMA / raster writes"""
        s = "-"
        for k, v in self.lines:
            if k > f:
                break
            s = v
        out = {}
        for t in s.split():
            m = re.match(r"(\w\w)@(\d+)=(\w\w)", t)
            if m:
                out.setdefault(int(m.group(1), 16), []).append((int(m.group(2)), int(m.group(3), 16)))
        return out


def window1(cap, f):
    """per line (left, right) of window 1 for frame f (HDMA writes to $2126 / $2127), or None"""
    w = cap.line_writes(f)
    if 0x26 not in w:
        return None
    left, right = [255] * 224, [254] * 224
    cur_l, cur_r = int(cap.regs[f]["w1l"]), int(cap.regs[f]["w1r"])
    ls, rs = dict(w[0x26]), dict(w.get(0x27, []))
    for y in range(224):
        cur_l = ls.get(y, cur_l)
        cur_r = rs.get(y, cur_r)
        left[y], right[y] = cur_l, cur_r
    return left, right


def tm_lines(cap, f):
    """main-screen layer mask per line from the HDMA writes to $212C"""
    w = cap.line_writes(f).get(0x2C)
    cur = int(cap.regs[f]["main"])
    out = []
    d = dict(w or [])
    for y in range(224):
        cur = d.get(y, cur)
        out.append(cur)
    return out


def bg_window(cap, f, n, bpp=4, dump=None):
    r = cap.regs[f]
    vram, cg, _ = cap.dump(dump if dump is not None else cap.dump_at(f))
    img, _ = render_bg(vram, cg, int(r[f"bg{n}_map"]), int(r[f"bg{n}_chr"]), bpp, r[f"bg{n}_dw"] == "true",
                       r[f"bg{n}_dh"] == "true")
    return window(img, int(r[f"bg{n}_hs"]), int(r[f"bg{n}_vs"]))


def obj_layer(cap, f):
    r = cap.regs[f]
    vram, cg, oam = cap.dump(cap.dump_at(f))
    if not os.path.exists(cap.path("video", f"f{cap.dump_at(f):06d}.oam")):
        return None
    spr = Image.new("RGBA", (256, 256), (0, 0, 0, 0))
    pal = palette(cg)
    px = spr.load()
    for e in reversed(oam_entries(oam, int(r["objmode"]))):
        if 224 <= e["y"] < 240:
            continue
        for ty in range(e["h"] // 8):
            for tx in range(e["w"] // 8):
                t = e["tile"]
                nn = (t & 0x100) | ((((t >> 4) + ty) & 0x0F) << 4) | (((t & 0x0F) + tx) & 0x0F)
                word = int(r["objbase"]) + (nn & 0xFF) * 16 + (int(r["objoff"]) if nn & 0x100 else 0)
                rows = decode_tile(vram, word * 2, 4)
                dx = (e["w"] // 8 - 1 - tx) if e["hf"] else tx
                dy = (e["h"] // 8 - 1 - ty) if e["vf"] else ty
                for yy in range(8):
                    for xx in range(8):
                        c = rows[7 - yy if e["vf"] else yy][7 - xx if e["hf"] else xx]
                        X, Y = e["x"] + dx * 8 + xx, (e["y"] + dy * 8 + yy) & 0xFF
                        if c and 0 <= X < 256 and Y < 256:
                            px[X, Y] = pal[128 + e["pal"] * 16 + c] + (255,)
    return spr.crop((0, 0, 256, 224))


def mask_lines(img, keep):
    """clear the lines where keep(y) is false"""
    out = img.copy()
    px = out.load()
    for y in range(img.size[1]):
        if not keep(y):
            for x in range(img.size[0]):
                px[x, y] = (0, 0, 0, 0)
    return out


def apply_window(img, win, inside):
    """keep only the pixels inside (inside=True) or outside window 1"""
    out = img.copy()
    px = out.load()
    left, right = win
    for y in range(224):
        for x in range(img.size[0]):
            fx = (2 * x) // 3 if img.size[0] == 384 else x
            inw = left[y] <= fx <= right[y]
            if inw != inside:
                px[x, y] = (0, 0, 0, 0)
    return out


def ff2_layers(cap, f):
    """FF2's layers of frame f as 256 x 224 RGBA, effects applied as FF2 shows them:
    TM bands, window 1 (C: BG1 shown inside; E: BG1 outside the circle, BG2 inside)"""
    r = cap.regs[f]
    tm = tm_lines(cap, f)
    win = window1(cap, f)
    wl = r["w1_layers"]
    out = {}
    for n, bpp in ((1, 4), (2, 4), (3, 2)):
        bit = 1 << (n - 1)
        img = mask_lines(bg_window(cap, f, n, bpp), lambda y: tm[y] & bit)
        if win and wl[n - 1] != "0":
            # window 1 masks the layer: "1" inside the window, "i" outside
            img = apply_window(img, win, inside=(wl[n - 1] == "i"))
        out[n] = img
    if int(r["sub"]) & 0x10 or (tm[100] & 0x10):
        out["obj"] = obj_layer(cap, f)
    return out


def scene_of(f):
    for s in SCENES:
        if s["frames"][0] <= f <= s["frames"][1]:
            return s
    return None


# ---- the art per layer, in map space, over the scene's scroll range ----

def layer_art(cap, scene, n, dumps):
    f0, f1 = scene["frames"]
    frames = [f for f in range(f0, f1 + 1) if f in cap.regs]
    r0 = cap.regs[frames[len(frames) // 2]]
    W = 512 if r0[f"bg{n}_dw"] == "true" else 256
    H = 512 if r0[f"bg{n}_dh"] == "true" else 256
    cols, rows = [], []
    for f in frames:
        r = cap.regs[f]
        if r[f"bg{n}_map"] != r0[f"bg{n}_map"]:
            continue
        hs, vs = int(r[f"bg{n}_hs"]), int(r[f"bg{n}_vs"])
        for x in range(256):
            c = (hs + x) % W
            if c not in cols:
                cols.append(c)
        for y in range(*BAND):
            v = (vs + 1 + y) % H
            if v not in rows:
                rows.append(v)
    if dumps == "all":
        dumps = [d for d in cap.dumps if f0 + 2 <= d <= f1 - 2]
    elif isinstance(dumps, tuple):          # a frame range: the dumps in it (before a palette fade)
        dumps = [d for d in cap.dumps if dumps[0] <= d <= dumps[1]]
    crops, seen_state = [], set()
    for d in dumps:
        r = cap.regs[d]
        vram, cg, _ = cap.dump(d)
        mw = int(r[f"bg{n}_map"]) * 2
        state = (vram[mw:mw + 0x2000], vram[int(r[f"bg{n}_chr"]) * 2:int(r[f"bg{n}_chr"]) * 2 + 0x8000], cg[:256])
        if state in seen_state:
            continue
        seen_state.add(state)
        full, _ = render_bg(vram, cg, int(r[f"bg{n}_map"]), int(r[f"bg{n}_chr"]), 4, r[f"bg{n}_dw"] == "true",
                            r[f"bg{n}_dh"] == "true")
        src = full.load()
        img = Image.new("RGBA", (len(cols), len(rows)), (0, 0, 0, 0))
        px = img.load()
        for j, v in enumerate(rows):
            for i, c in enumerate(cols):
                px[i, j] = src[c, v]
        crops.append(img)
    # distinct map states only (mouth cels, fire frames), trimmed to the art's box
    uniq, seen = [], set()
    for c in crops:
        k = c.tobytes()
        if k not in seen:
            seen.add(k)
            uniq.append(c)
    box = None
    for c in uniq:
        b = c.getbbox()
        if b:
            box = b if box is None else (min(box[0], b[0]), min(box[1], b[1]), max(box[2], b[2]), max(box[3], b[3]))
    return [c.crop(box) for c in uniq], box, len(crops)


def stack(imgs, dim):
    """images one under the other, each padded to whole blocks (so identical blocks share)"""
    w = max(i.size[0] for i in imgs)
    hs = [-(-i.size[1] // dim) * dim for i in imgs]
    out = Image.new("RGBA", (w, sum(hs)), (0, 0, 0, 0))
    y = 0
    for i, h in zip(imgs, hs):
        out.paste(i, (0, y))
        y += h
    return out


def tiles_with_flips(img, dim):
    """unique dim x dim blocks of an RGBA picture by pixels, and with X / Y flips allowed"""
    w, h = img.size
    px = img.load()
    plain, flipped = set(), set()
    for by in range(0, h, dim):
        for bx in range(0, w, dim):
            b = [[(px[bx + i, by + j][0] << 16 | px[bx + i, by + j][1] << 8 | px[bx + i, by + j][2]) + 1
                  if bx + i < w and by + j < h and px[bx + i, by + j][3] else 0
                  for i in range(dim)] for j in range(dim)]
            if not any(c for r in b for c in r):
                continue
            plain.add(tuple(tuple(r) for r in b))
            keys = [k for k, _, _ in flips(b)]
            flipped.add(min(keys))
    return len(plain), len(flipped)


# ---- text ----

def rom_text(rom):
    """the intro's text from $83:DCF4: story pages (24-column lines) and the typed dialogue"""
    def lorom(a):
        return (a >> 16 & 0x7F) * 0x8000 + (a & 0x7FFF)
    # story lines: word offsets from $83:DCB8 (B: table $83:DCB8, D: table $83:DE44; $0994 a blank
    # line, $FFFF the end), 24 characters each, drawn by $80:D066
    story = []
    for tab in (0x83DCB8, 0x83DE44):
        lines = []
        for i in range(64):
            o = rom[lorom(tab) + 2 * i] | rom[lorom(tab) + 2 * i + 1] << 8
            if o == 0xFFFF:
                break
            lines.append("" if o == 0x0994 else rom[lorom(0x83DCB8) + o:lorom(0x83DCB8) + o + 24].decode("ascii"))
        while lines and not lines[-1]:
            lines.pop()
        story.append(lines)
    # $FD Haggar speaks (text attribute $3800: palette 6), $FB Maki ($3400: palette 5), $FC Haggar's
    # second face ($80:B142), $FA new line, $FE end of page (56 frames, then the page is cleared),
    # $FF end of the scene's text; a line wraps after 24 characters ($80:B0F9)
    d = rom[lorom(0x83DF80):lorom(0x83E1A0)]
    pages, cur, speaker = [], [""], None
    for a, b in enumerate(d):
        if b == 0x1E:
            break
        if b in (0xFD, 0xFB):
            speaker = {0xFD: "Haggar", 0xFB: "Maki"}[b]
            continue
        if b == 0xFC:
            continue
        if b == 0xFA:
            cur.append("")
        elif b in (0xFE, 0xFF):
            pages.append((speaker, cur, "F" if 0x83DF80 + a >= 0x83E0E1 else "E"))
            cur = [""]
        else:
            if len(cur[-1]) == 24:
                cur.append("")
            cur[-1] += chr(b)
    return story, pages


class Font16:
    """FF2's intro font: 8 x 16, BG3 characters at word $2000, top tile c - $20, bottom c + $20"""

    def __init__(self, vram, cgram):
        self.vram = vram
        self.cg = palette(cgram)

    def glyph(self, ch):
        return [decode_tile(self.vram, (0x2000 * 2 + (ord(ch) - 0x20 + o) * 16) & 0xFFFF, 2) for o in (0, 0x40)]

    def draw(self, img, x, y, text, pal):
        px = img.load()
        cols = [q4(c) for c in self.cg[pal * 4:pal * 4 + 4]]
        for i, ch in enumerate(text):
            if ch == " ":
                continue
            top, bot = self.glyph(ch)
            for gy, row in enumerate(top + bot):
                for gx, c in enumerate(row):
                    if c:
                        px[x + i * 8 + gx, y + gy] = cols[c] + (255,)


# ---- the converted frame ----

CIRCLE = (64, 112)                       # FF2's circle window centre (x, line), radius 1-56 (E)
CIRCLE_STEPS = [9, 18, 27, 36, 45, 56]   # the CPS-1 substitute's sprite cuts


def circle_cut(img, rad):
    out = img.copy()
    px = out.load()
    for y in range(img.size[1]):
        for x in range(img.size[0]):
            if (x - CIRCLE[0]) ** 2 + (y - CIRCLE[1]) ** 2 > rad * rad:
                px[x, y] = (0, 0, 0, 0)
    return out


def converted(cap, f, report=None):
    """frame f the project's way at 384 x 224"""
    L = ff2_layers(cap, f)
    win = window1(cap, f)
    if win and cap.regs[f]["w1_layers"].startswith("1i"):
        # E: the office stays whole (a scroll layer); Maki's room is the sprite cut of the
        # largest step radius not over FF2's radius on this frame
        tm = tm_lines(cap, f)
        rad = max(0, (win[1][CIRCLE[1]] - win[0][CIRCLE[1]]) // 2) if win[0][CIRCLE[1]] <= win[1][CIRCLE[1]] else 0
        step = max([r for r in CIRCLE_STEPS if r <= rad], default=0)
        L[1] = mask_lines(bg_window(cap, f, 1), lambda y: tm[y] & 1)
        L[2] = circle_cut(mask_lines(bg_window(cap, f, 2), lambda y: tm[y] & 2), step)
    img = Image.new("RGBA", (384, 224), (0, 0, 0, 255))
    sc = scene_of(f)
    order = [n for n, _, _ in sc["layers"]] if sc else [2, 1]
    junk = []
    if sc and sc["key"] == "B":
        # FF2 adds BG2 (the fire, sub screen only) onto BG1 and the backdrop: on CPS-1 the fire is
        # drawn opaque in front of the photo
        L[2] = mask_lines(bg_window(cap, f, 2), lambda y: BAND[0] <= y < BAND[1]) if int(cap.regs[f]["sub"]) & 2 else L[2]
    for n in order:
        _, _, fit = cost(widen(L[n]), 16, f"frame {f} BG{n}", junk)
        img.alpha_composite(fit)
    if "obj" in L and L["obj"] is not None:
        _, _, fit = cost(widen(L["obj"]), 16, "", junk)
        img.alpha_composite(fit)       # the eye flames, opaque (no colour add)
    # text unwidened, 24 columns centred: FF2 columns 4-27 (x 32-223) -> x 96-287
    t = L[3]
    tq = Image.new("RGBA", (384, 224), (0, 0, 0, 0))
    tp, sp = tq.load(), t.load()
    for y in range(224):
        for x in range(256):
            c = sp[x, y]
            if c[3] and 0 <= x + 64 < 384:
                tp[x + 64, y] = q4(c[:3]) + (255,)
    img.alpha_composite(tq)
    # brightness: FF2's $2100 nibble -> CPS-1's brightness nibble (4 bits, the same 16 levels)
    b = int(cap.regs[f]["bright"])
    if b < 15:
        img = Image.eval(img.convert("RGB"), lambda v: v * b // 15).convert("RGBA")
    return img


def label_sheet(items, cols, path, size=(W43, H43)):
    lab = 22
    rows = -(-len(items) // cols)
    sheet = Image.new("RGB", (cols * (size[0] + 8), rows * (size[1] + lab)), (24, 24, 24))
    d = ImageDraw.Draw(sheet)
    for i, (im, text) in enumerate(items):
        x, y = (i % cols) * (size[0] + 8), (i // cols) * (size[1] + lab)
        sheet.paste(im.convert("RGB").resize(size, Image.NEAREST), (x, y + lab))
        d.text((x + 4, y + 5), text, fill=(255, 255, 255))
    sheet.save(path)


def main():
    rom_path, out = sys.argv[1:3]
    cap = Capture(sys.argv[3:])
    rom = open(rom_path, "rb").read()
    os.makedirs(os.path.join(out, "intro_mockups"), exist_ok=True)
    report = []

    # ---- FF2 over time ----
    label_sheet([(at43(cap.shot(f)), f"frame {f}: {t}") for f, t in KEY], 3, os.path.join(out, "intro_ff2.png"))

    # ---- converted key frames ----
    items = []
    subst = {2330: "C: the screen is black between flashes (the band opening is not seen)",
             4008: "CPS-1: Maki's room cut to a circle as sprites, step radius 27 (FF2 29)",
             1300: "CPS-1: fire opaque in front of the photo (no colour add)",
             6432: "CPS-1: eye flames opaque sprites (no colour add)"}
    for f, t in KEY:
        im = converted(cap, f)
        im.convert("RGB").save(os.path.join(out, "intro_mockups", f"f{f:06d}.png"))
        items.append((at43(im), f"{f}: {subst.get(f, t)}"))
    label_sheet(items, 3, os.path.join(out, "intro_mockups.png"))

    # ---- costs per scene and layer ----
    tot = Counter()
    for sc in SCENES:
        report.append(f"== {sc['key']} {sc['name']} (frames {sc['frames'][0]}-{sc['frames'][1]}, "
                      f"{sc['frames'][1] - sc['frames'][0] + 1} frames)")
        for n, role, dumps in sc["layers"]:
            crops, box, nd = layer_art(cap, sc, n, dumps)
            wide = [widen(c) for c in crops]
            w, h = wide[0].size
            res = {}
            for dim, name in ((32, "scroll3"), (16, "scroll2 / sprites")):
                t, p, _ = cost(stack(wide, dim), dim, f"  BG{n} {role}: {w} x {h} widened, {len(crops)} map state(s) "
                               f"of {nd} dumps, as {name} {dim} x {dim}", report)
                res[dim] = (t, p)
            pl, fl = tiles_with_flips(stack(wide, 16), 16)
            report.append(f"    16 x 16 by pixels: {pl} unique, {fl} with X / Y flips")
            tot[("sc3", sc["key"])] += res[32][0]
            tot[("16", sc["key"])] += res[16][0]
            for v_f, v_name in sc.get("variants", {}).get(role.split(",")[0], []):
                r = cap.regs[v_f]
                vram, cg, _ = cap.dump(v_f)
                rep2 = []
                full, _ = render_bg(vram, cg, int(r[f"bg{n}_map"]), int(r[f"bg{n}_chr"]), 4, True, False)
                c2 = window(full, int(r[f"bg{n}_hs"]), int(r[f"bg{n}_vs"]))
                t2, p2, _ = cost(widen(c2), 16, f"  BG{n} {role} {v_name} (frame {v_f})", rep2)
                report.extend(rep2)
                report.append(f"    {v_name}: the same tiles; fitted alone it packs into {p2} palettes, but the blend needs "
                              f"a {v_name} counterpart of each colour palette, pen by pen")
        if sc.get("sprites"):
            a, b = sc["sprites"]
            cels, keys = [], set()
            for f in range(a, b + 1):
                if f not in cap.regs:
                    continue
                o = obj_layer(cap, f)
                if o is None or not o.getbbox():
                    continue
                k = o.tobytes()
                if k in keys:
                    continue
                keys.add(k)
                bb = o.getbbox()
                cels.append(o.crop((bb[0] & ~7, bb[1], bb[2], bb[3])))
            if cels:
                wide = [widen(c) for c in cels]
                t, p, _ = cost(stack(wide, 16), 16, f"  OBJ eye flames: {len(cels)} distinct screen states "
                               f"{a}-{b} (both eyes, as drawn), as 16 x 16 sprites", report)
                tot[("spr", sc["key"])] += t

    # ---- the circle (E) in steps: sprite cels of Maki's room cut by circles ----
    # Maki's room in every mouth state of the scene, cut by the circle at each step radius
    rooms, seen = [], set()
    for d in cap.dumps:
        if 4040 <= d <= 5620:
            im = mask_lines(bg_window(cap, d, 2, dump=d), lambda y: BAND[0] <= y < BAND[1])
            if im.tobytes() not in seen:
                seen.add(im.tobytes())
                rooms.append(im)
    full_cut, step_cut = [], []
    for room in rooms:
        for rad in CIRCLE_STEPS:
            c = widen(circle_cut(room, rad)).crop((0, 48, 384, 144))
            step_cut.append(c)
            if rad == CIRCLE_STEPS[-1]:
                full_cut.append(c)
    t_one, p_one, _ = cost(stack(full_cut, 16), 16, f"  E: Maki's circle, full, {len(rooms)} mouth states, as 16 x 16 "
                           f"sprites over the office", report)
    t_steps, _, _ = cost(stack(step_cut, 16), 16, f"  E: the circle in {len(CIRCLE_STEPS)} steps (radius "
                         f"{CIRCLE_STEPS}), {len(rooms)} mouth states", report)

    # ---- text ----
    story, pages = rom_text(rom)
    chars = sorted({c for p in story for ln in p for c in ln} | {c for _, p, _ in pages for ln in p for c in ln})
    chars = [c for c in chars if c != " "]
    report.append(f"== text: story pages {len(story)} ({sum(len(p) for p in story)} lines of 24), dialogue pages "
                  f"{len(pages)}; {len(chars)} distinct glyphs {''.join(chars)}: 8 x 16 = {2 * len(chars)} scroll1 "
                  f"cells (title.md's count: a cell a unit); 3 text palettes (story white, Haggar blue, Maki orange)")
    hud = set(" .0123456789ABCDEFGHIJKLMNOPRSTUVWY")
    report.append(f"   in the HUD's 8 x 8 font instead: glyphs it lacks {''.join(sorted(set(chars) - hud))}")
    vram, cg, _ = cap.dump(1500)
    font = Font16(vram, cg)
    vram2, cg2, _ = cap.dump(cap.dump_at(4300))
    font2 = Font16(vram2, cg2)
    tp = []
    for k, p in zip("BD", story):
        for part in range(0, len(p), 12):
            im = Image.new("RGBA", (384, 224), (0, 0, 0, 255))
            for i, ln in enumerate(p[part:part + 12]):
                font.draw(im, 96, 16 + 16 * i, ln, 4)
            tp.append((im, f"{k} story lines {part + 1}-{min(len(p), part + 12)} of {len(p)} "
                           f"(scroll up 1 px / 2 frames, a line every 32)"))
    for spk, lines, sc in pages:
        im = Image.new("RGBA", (384, 224), (0, 0, 0, 255))
        for i, ln in enumerate(lines):
            font2.draw(im, 96, 160 + 16 * i, ln, 6 if spk == "Haggar" else 5)
        who = spk if sc == "E" else "Maki's words, in Haggar's colour (speaker left at $FD)"
        tp.append((im, f"{sc} {who}: 1 char / 4 frames, page held 56 frames"))
    label_sheet([(at43(im), t) for im, t in tp], 4, os.path.join(out, "intro_text.png"))

    # ---- totals ----
    sc3 = sum(v for (k, _), v in tot.items() if k == "sc3")
    s16 = sum(v for (k, _), v in tot.items() if k == "16")
    spr = sum(v for (k, _), v in tot.items() if k == "spr")
    report.append("== totals")
    report.append(f"   pictures as scroll3 32 x 32: {sc3} codes; as 16 x 16: {s16} codes; eye flames {spr} sprite codes; "
                  f"circle in steps {t_steps} sprite codes (one full circle {t_one})")
    for (k, s), v in sorted(tot.items()):
        report.append(f"   {k} {s}: {v}")
    open(os.path.join(out, "intro_costs.txt"), "w").write("\n".join(report) + "\n")
    print("\n".join(report))


if __name__ == "__main__":
    main()
