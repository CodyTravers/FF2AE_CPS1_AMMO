"""Compare the snapshots of two sandbox runs (the same script on two sets or two builds) pixel for
pixel, in the order MAME wrote them; or (--mesen) a run's backgrounds against FF2's frames captured
in Mesen at the same camera.

usage: python3 -I snap_compare.py <run dir A> <run dir B>
       python3 -I snap_compare.py --mesen-pick <run dir> <dump base>...     (prints SNAP_BOOT=...)
       python3 -I snap_compare.py --mesen <run dir> <dump base>... [--out <dir>]

Each run dir is a run_sandbox.sh / video_sandbox.sh scratch dir: snap/<set>/*.png and
sandbox_log.tsv. A snapshot is named by its "# shell ... snap n <name>" or "# snapboot n" log
line where there is one. Prints one line per snapshot pair and a total; exit status 1 when any
pair differs or the counts differ.

--mesen: the run is a -DBOT -DSNAP_BG build (the layers alone, no sprites) with
DUMP_BOOT=0-<last> DUMP_RANGES=FFF83C:4,FFF936:8 (Stats.adc6 and phase; Stats.cam_copy: FF2's
background scroll copies $2032-$2038 after each game frame, logged per boot frame). A dump base is a Mesen work-RAM / VRAM / CGRAM
/ PPU dump of FF2 (captures/record_stages_chain.sh: captures/stages_2p/seg*/dumps/a<area>_<tag>_f<frame>,
the .vram, .cgram and .ppu files). --mesen-pick finds, for each dump, a boot frame of the run in play in
the same area whose scroll copies equal the dump's ($7E:2032-$2038 in its work RAM; failing that, the
nearest within the offsets tried below) and prints the SNAP_BOOT list for a
second run of the same build. --mesen then compares each "# snapboot" snapshot with its dump:

- FF2's side: BG1 (the street) and BG2 (the back layer) drawn from the dump's VRAM tilemaps and
  CGRAM, mode 1's order without sprites and BG3 (BG1 high, BG2 high, BG1 low, BG2 low), colours as
  CPS-1 shows them (4 bits a component, n * 17);
- the build's side: the snapshot (384 x 224);
- pixel (X, r) of the snapshot shows the street at FF2 world (3h // 2 + X) * 2 // 3, v + 1 + r and
  the back layer at (3h2 // 2 + X) * 2 // 3, v2 + 1 + r (h, v, h2, v2: the build's scroll copies,
  main.c scroll_from_camera); FF2's pixel there is composed from both layers' VRAM pixels at those
  world positions (the tilemaps hold the world modulo their size);
- lines 48-215 are compared (FF2's picture is lines 16-215; the HUD covers 16-47); a snapshot may
  show the game frame before or after the logged one, so the copies are tried with offsets of
  -3..3 (x) and -1..1 (y), then each layer's y apart within -8..8 (a camera moving vertically, up
  to 4 lines a frame), and the best match is reported with its offset.
Per snapshot and per area: pixels compared, equal, within one 4-bit step on every component, and
the mean difference (0-255 a component). --out writes FF2's frame drawn at the build's widths next
to the snapshot (and their difference) for each pair.
"""
import glob
import os
import re
import sys
from collections import defaultdict

import numpy as np
from PIL import Image


def snaps(d):
    return sorted(p for p in glob.glob(os.path.join(d, "snap", "*", "*.png")))


def names(d):
    out = []
    log = os.path.join(d, "sandbox_log.tsv")
    if os.path.exists(log):
        for line in open(log):
            m = re.match(r"# shell MAME frame (\d+) .*: snap \d+ (.*)$", line) or re.match(r"# snapboot \d+ (\d+) \(MAME frame (\d+)\)", line)
            if m:
                out.append(line.strip()[2:])
    return out


def main(a, b):
    sa, sb = snaps(a), snaps(b)
    na = names(a)
    bad = 0
    for i, (p, q) in enumerate(zip(sa, sb)):
        x = np.asarray(Image.open(p).convert("RGB"))
        y = np.asarray(Image.open(q).convert("RGB"))
        same = x.shape == y.shape and (x == y).all()
        n = int((x != y).any(2).sum()) if x.shape == y.shape else -1
        bad += not same
        label = na[i] if i < len(na) else ""
        print(f"{'same' if same else 'DIFF'}\t{os.path.basename(p)}\t{os.path.basename(q)}\t{n} px\t{label}")
    if len(sa) != len(sb):
        print(f"COUNT {len(sa)} vs {len(sb)}")
        bad += 1
    print(f"# {min(len(sa), len(sb))} pairs, {bad} different")
    return 1 if bad else 0


# ---------------------------------------------------------------- against FF2 (Mesen dumps)

ROW0, ROW1 = 48, 216                   # snapshot lines compared
DX, DY = 3, 1                          # offsets tried around the logged scroll copies
DY2 = 8                                # then the two layers' y apart (a camera moving vertically)


def cam_log(d):
    """boot frame -> ((h, v, h2, v2), area, phase) from the run's '# dump boot <n> fff936: ..' (Stats.cam_copy)
    and '# dump boot <n> fff83c: ..' lines (Stats.adc6, phase)"""
    cam, ap = {}, {}
    for line in open(os.path.join(d, "sandbox_log.tsv")):
        m = re.match(r"# dump boot (\d+) (fff936|fff83c): (.*)", line, re.I)
        if m:
            b = [int(x, 16) for x in m.group(3).split()]
            w = tuple((b[2 * i] << 8) | b[2 * i + 1] for i in range(len(b) // 2))
            (cam if m.group(2).lower() == "fff936" else ap)[int(m.group(1))] = w
    return {f: (c, ap.get(f, (-1, -1))[0], ap.get(f, (-1, -1))[1]) for f, c in cam.items()}


def pick(cams, area, t):
    """the boot frame in play in that area whose scroll copies are nearest the dump's: exact, else the
    same street copies and the nearest back layer, else the street x within 3 (the offsets tried); a back
    layer that loops (HDMA bg2_mod) is not matched"""
    fs = [f for f, (c, a, ph) in cams.items() if a == area and ph == 0]
    m = HDMA.get(area, {}).get("bg2_mod")
    if m:
        # FF2's back layer is the same 512 pixels of tilemap at any x: drawn at the build's own x
        cams = {f: ((cams[f][0][0], cams[f][0][1], t[2], cams[f][0][3]),) + tuple(cams[f][1:]) for f in fs}
    if not fs:
        return None, "no frame of the area in play"
    def dist(f):
        c = cams[f][0]
        return (abs(c[0] - t[0]) + abs(c[1] - t[1]) * 4, abs(c[2] - t[2]) + abs(c[3] - t[3]), f)
    f = min(fs, key=dist)
    c = cams[f][0]
    if c == t:
        return f, "exact"
    if abs(c[0] - t[0]) <= DX and c[1] == t[1] and abs(c[2] - t[2]) <= DX and c[3] == t[3]:
        return f, "within the offsets tried"
    return None, f"nearest {c}: none within the offsets tried"


def ppu(base):
    out = {}
    for line in open(base + ".ppu"):
        f = line.split()
        if f and f[0] in ("bg0", "bg1"):
            out[f[0]] = {f[i]: f[i + 1] for i in range(1, len(f) - 1, 2)}
    return out


def dump_cam(base):
    """FF2's background scroll copies $7E:2032-$2038 in the dump's work RAM (the PPU's scroll registers
    hold them modulo the tilemap)"""
    w = open(base + ".wram", "rb").read()
    return tuple(w[a] | (w[a + 1] << 8) for a in (0x2032, 0x2034, 0x2036, 0x2038))


def layer(vram, cg, reg):
    """a BG's whole tilemap: colours (H, W, 3) as CPS-1 shows them and priority (H, W): 0 none, 1 low, 2 high"""
    m, c = int(reg["map"]), int(reg["chr"])
    dw, dh = reg["dw"] == "true", reg["dh"] == "true"
    tw, th = (64 if dw else 32), (64 if dh else 32)
    v = np.frombuffer(vram, np.uint8)
    col = np.zeros((th * 8, tw * 8, 3), np.uint8)
    pri = np.zeros((th * 8, tw * 8), np.uint8)
    cgw = np.frombuffer(cg, "<u2")
    rgb = np.stack([(cgw & 31), (cgw >> 5) & 31, (cgw >> 10) & 31], 1).astype(np.int32)
    rgb = ((((rgb << 3) | (rgb >> 2)) >> 4) * 17).astype(np.uint8)
    cache = {}
    for ty in range(th):
        for tx in range(tw):
            screen = (tx // 32) + (ty // 32) * (2 if dw else 1)
            a = ((m + screen * 0x400 + (ty % 32) * 32 + (tx % 32)) * 2) & 0xFFFF
            e = int(v[a]) | (int(v[a + 1]) << 8)
            t, pn = e & 0x3FF, (e >> 10) & 7
            if t not in cache:
                o = (c * 2 + t * 32) & 0xFFFF
                rows = np.zeros((8, 8), np.uint8)
                for y in range(8):
                    p = [int(v[(o + (pl // 2) * 16 + y * 2 + (pl & 1)) & 0xFFFF]) for pl in range(4)]
                    for x in range(8):
                        rows[y, x] = sum(((p[pl] >> (7 - x)) & 1) << pl for pl in range(4))
                cache[t] = rows
            tile = cache[t]
            if e & 0x4000:
                tile = tile[:, ::-1]
            if e & 0x8000:
                tile = tile[::-1, :]
            sl = (slice(ty * 8, ty * 8 + 8), slice(tx * 8, tx * 8 + 8))
            col[sl] = rgb[pn * 16 + tile]
            pri[sl] = np.where(tile > 0, 2 if e & 0x2000 else 1, 0)
    return col, pri


# FF2's line scroll by area (HDMA): area 9 shows BG2's lines 0-87 at $DC6F (half the second layer's x, type
# $2D), area 10 BG1's lines 0-135 at $DC6F (the posts over the train, type $20; the build draws them as
# sprites, which a -DSNAP_BG snapshot leaves out, so those BG1 pixels are left out of FF2's side too)
HDMA = {9: dict(bg2_lines=88, bg2_div=2, channel=0x20), 10: dict(bg1_band=136, bg2_mod=512, channel=0x10)}


def ff2_view(l0, l1, cam, ref, area=None, hdma_on=0xFF):
    """FF2's composite at the snapshot's pixels for the build's scroll copies cam = (h, v, h2, v2);
    ref: the dump's own copies (the window its tilemaps hold). Returns colours (rows, 384, 3) and a
    mask of the pixels FF2's dump holds (inside its screen, a layer pixel there)."""
    (c0, p0), (c1, p1) = l0, l1
    h, v, h2, v2 = cam
    X = np.arange(384)
    r = np.arange(ROW0, ROW1)
    xs, xb = ((3 * h) // 2 + X) * 2 // 3, ((3 * h2) // 2 + X) * 2 // 3
    ys, yb = v + 1 + r, v2 + 1 + r
    hd = dict(HDMA.get(area, {}))
    if hd and not (hdma_on & hd["channel"]):     # the dump's channel off ($244D): no line scroll
        hd = {k: v for k, v in hd.items() if k not in ("bg2_lines", "bg1_band")}
    xb = np.broadcast_to(xb[None, :], (len(r), len(X))).copy()
    if "bg2_lines" in hd:                 # snapshot line r shows FF2's screen line r
        sky = r < hd["bg2_lines"]
        xb[sky, :] = (((3 * (h2 // hd["bg2_div"])) // 2 + X) * 2 // 3)[None, :]
    ok = ((xs >= ref[0]) & (xs < ref[0] + 256))[None, :] & ((ys >= ref[1] + 1) & (ys < ref[1] + 225))[:, None]
    if not hd:
        ok &= ((xb[0] >= ref[2]) & (xb[0] < ref[2] + 256))[None, :] & ((yb >= ref[3] + 1) & (yb < ref[3] + 225))[:, None]
    H0, W0 = p0.shape
    H1, W1 = p1.shape
    a_c, a_p = c0[(ys % H0)[:, None], (xs % W0)[None, :]], p0[(ys % H0)[:, None], (xs % W0)[None, :]]
    b_c, b_p = c1[(yb % H1)[:, None], xb % W1], p1[(yb % H1)[:, None], xb % W1]
    if "bg1_band" in hd:
        a_p = np.where((r < hd["bg1_band"])[:, None], 0, a_p)
    out = np.zeros(a_c.shape, np.uint8)
    have = np.zeros(a_p.shape, bool)
    for cc, pp, want in ((a_c, a_p, 2), (b_c, b_p, 2), (a_c, a_p, 1), (b_c, b_p, 1)):
        m = (pp == want) & ~have
        out[m] = cc[m]
        have |= m
    return out, ok & have


def mesen_pick(run, bases):
    cams = cam_log(run)
    picks = []
    for base in bases:
        t = dump_cam(base)
        area = int(re.search(r"a(\d+)_", os.path.basename(base)).group(1))
        f, how = pick(cams, area, t)
        print(f"# {os.path.basename(base)}: FF2 copies {t}, boot frame {f} ({how})", file=sys.stderr)
        if f is not None:
            picks.append(f)
    print("SNAP_BOOT=" + ",".join(str(f) for f in sorted(set(picks))))


def mesen(run, bases, out=None):
    cams = cam_log(run)
    snapfiles = snaps(run)
    shots = []
    for line in open(os.path.join(run, "sandbox_log.tsv")):
        m = re.match(r"# snapboot (\d+) (\d+) \(MAME frame (\d+)\)", line)
        if m:
            shots.append((int(m.group(1)), int(m.group(2))))
    by_boot = {b: snapfiles[n] for n, b in shots if n < len(snapfiles)}
    per_area = defaultdict(lambda: np.zeros(4))
    if out:
        os.makedirs(out, exist_ok=True)
    print("dump\tboot frame\tFF2 copies\tbuild copies\toffset\tcompared\tequal\twithin one step\tmean diff")
    for base in bases:
        t = dump_cam(base)
        area = int(re.search(r"a(\d+)_", os.path.basename(base)).group(1))
        boot, how = pick({b: cams[b] for b in by_boot if b in cams}, area, t)
        if boot is None:
            print(f"{os.path.basename(base)}\t-\t{t}\t{how}")
            continue
        snap = np.asarray(Image.open(by_boot[boot]).convert("RGB"))[ROW0:ROW1].astype(np.int16)
        vram, cg, regs = open(base + ".vram", "rb").read(), open(base + ".cgram", "rb").read(), ppu(base)
        en = open(base + ".wram", "rb").read()[0x244D]     # FF2's HDMA channels on
        l0, l1 = layer(vram, cg, regs["bg0"]), layer(vram, cg, regs["bg1"])
        best = None
        c = cams[boot][0]
        for dy in range(-DY, DY + 1):
            for dx in range(-DX, DX + 1):
                for dx2 in range(-DX, DX + 1):
                    cam = (c[0] + dx, c[1] + dy, c[2] + dx2, c[3] + dy)
                    ff, ok = ff2_view(l0, l1, cam, t, area, en)
                    if ok.sum() < 0.5 * ok.size:
                        continue
                    d = np.abs(ff.astype(np.int16) - snap).max(2)
                    eq = int(((d == 0) & ok).sum())
                    if best is None or eq / ok.sum() > best[0]:
                        best = (eq / ok.sum(), (dx, dy, dx2), ff, ok, d)
        if best is None:
            print(f"{os.path.basename(base)}\t{boot}\t{t}\t{c}\tno overlap")
            continue
        # a camera moving up or down: the layers' y offsets refined apart (-DY2..DY2 each)
        dx, dy, dx2 = best[1]
        for ddy in range(-DY2, DY2 + 1):
            for ddy2 in range(-DY2, DY2 + 1):
                cam = (c[0] + dx, c[1] + ddy, c[2] + dx2, c[3] + ddy2)
                ff, ok = ff2_view(l0, l1, cam, t, area, en)
                if ok.sum() < 0.5 * ok.size:
                    continue
                d = np.abs(ff.astype(np.int16) - snap).max(2)
                eq = int(((d == 0) & ok).sum())
                if eq / ok.sum() > best[0]:
                    best = (eq / ok.sum(), (dx, ddy, dx2, ddy2), ff, ok, d)
        frac, off, ff, ok, d = best
        n = int(ok.sum())
        eq = int(((d == 0) & ok).sum())
        near = int(((d <= 17) & ok).sum())
        mean = float(np.abs(ff.astype(np.int16) - snap)[ok].mean())
        per_area[area] += (n, eq, near, mean * n)
        print(f"{os.path.basename(base)}\t{boot}\t{t}\t{c}\t{off}\t{n}\t{100 * eq / n:.2f}%\t{100 * near / n:.2f}%\t{mean:.2f}")
        if out:
            pic = Image.new("RGB", (384 * 3 + 16, ROW1 - ROW0), (40, 0, 40))
            pic.paste(Image.fromarray(np.where(ok[:, :, None], ff, 0).astype(np.uint8)), (0, 0))
            pic.paste(Image.fromarray(snap.astype(np.uint8)), (384 + 8, 0))
            diff = np.where(ok & (d > 0), 255, 0).astype(np.uint8)
            pic.paste(Image.fromarray(np.stack([diff, diff // 2, diff // 2], 2)), (768 + 16, 0))
            pic.save(os.path.join(out, os.path.basename(base) + ".png"))
    print("# per area: compared pixels, equal, within one 4-bit step, mean difference")
    for a, (n, eq, near, msum) in sorted(per_area.items()):
        print(f"# area {a}: {int(n)} px, {100 * eq / n:.2f}% equal, {100 * near / n:.2f}% within one step, mean {msum / n:.2f}")


if __name__ == "__main__":
    if sys.argv[1] == "--mesen-pick":
        mesen_pick(sys.argv[2], sys.argv[3:])
    elif sys.argv[1] == "--mesen":
        args = sys.argv[2:]
        o = args[args.index("--out") + 1] if "--out" in args else None
        args = [x for i, x in enumerate(args) if x != "--out" and (i == 0 or args[i - 1] != "--out")]
        mesen(args[0], args[1:], o)
    else:
        sys.exit(main(*sys.argv[1:3]))
