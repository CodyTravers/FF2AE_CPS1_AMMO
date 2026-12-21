"""Stage 5's water (type $22, areas 13-14) frame by frame: FF2's screens against a sandbox run's snapshots.

usage: python3 -I water_frames.py <ff2 frames dir> <run dir> <water_lines addr> [--rows a-b] [--out <dir>]

<ff2 frames dir>: captures/record_frames.sh's output (every frame's a<area>_frame_f<n>.{wram,vram,cgram,ppu}
and f<n>.png). <run dir>: a -DBOT -DSNAP_BG run with consecutive SNAP_BOOT frames and DUMP_RANGES
FFF83C:4,FFF936:8,<water_lines>:20 (Stats.adc6 / phase, Stats.cam_copy, venice.c water_lines: line[8], dc7f,
phase). The water's rows: --rows (default 80-107: area 13's band, where BG2 shows).

Per screen row r of the band and frame, the BG2 x offset the picture shows ("sway") is measured: FF2's
screen row against BG2's tilemap (the frame's VRAM and CGRAM, 4-bit colours as CPS-1 shows them) at
x = $2036 + s + x', line $2038 + 1 + r, and the snapshot's row against the same tilemap at the build's
widening ((3 h2 // 2 + X) * 2 // 3 + s, h2 = Stats.cam_copy[2]), s in -3..3, the s with the most equal
pixels (rows with under 24 equal pixels at the best s are left out). Expected: FF2's HDMA sends line L of
BG2 the x of $DC6F + 2 (L & 7) (screen row r shows line $2038 + 1 + r), i.e. sway t[(p + 4 k) & 31] of
$84:F265 with p = ($ADC8 & $3E) / 2 and k = L & 7; the build's cells show phase p's pattern
(water_lines.phase). Prints, per FF2 frame and per snapshot: the frame clock's phase, the 8 sways
expected from the phase of this frame and of the frame before, the rows' measured sways, which one they
match, and the equal pixels at the measured sways; then the frames where the measured pattern changes.
--out writes FF2's band next to the snapshot's (each widened to 4:3, 896 px across in all) per frame.
"""
import glob
import os
import re
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from snap_compare import layer, ppu  # noqa: E402

ROM = os.path.join(HERE, "..", "..", "rom", "ff2.sfc")
SWAY = 0x84F265


def sway_table():
    rom = open(ROM, "rb").read()
    o = ((SWAY >> 16) & 0x7F) * 0x8000 + (SWAY & 0xFFFF) - 0x8000
    return [int.from_bytes(rom[o + 2 * i:o + 2 * i + 2], "little", signed=True) for i in range(32)]


def expected(t, p):
    """the 8 sways (k = line & 7) of phase p"""
    return tuple(t[(p + 4 * k) & 31] for k in range(8))


def w16(b, a):
    return b[a] | (b[a + 1] << 8)


def s16(v):
    return v - 65536 if v >= 32768 else v


def measure(row, ref_rows, xs_fn, smax=3):
    """the sway s whose tilemap pixels equal the row's most (row: (W, 3) colours; ref_rows: the tilemap's colours
    and opacity at the row's line; xs_fn(s): tilemap x per pixel)"""
    col, op = ref_rows
    W = col.shape[0]
    best = None
    for s in range(-smax, smax + 1):
        xs = xs_fn(s) % W
        eq = int(((np.abs(col[xs] - row).max(1) == 0) & op[xs]).sum())
        if best is None or eq > best[0]:
            best = (eq, s)
    return best


def run_log(d, addr):
    cams, water, shots = {}, {}, []
    if not os.path.exists(os.path.join(d, "sandbox_log.tsv")):
        return cams, water, shots
    for line in open(os.path.join(d, "sandbox_log.tsv")):
        m = re.match(r"# dump boot (\d+) ([0-9a-fA-F]+): (.*)", line)
        if m:
            b = [int(x, 16) for x in m.group(3).split()]
            a = m.group(2).lower()
            if a == "fff936":
                cams[int(m.group(1))] = tuple((b[2 * i] << 8) | b[2 * i + 1] for i in range(4))
            elif a == addr.lower():
                water[int(m.group(1))] = b
            continue
        m = re.match(r"# snapboot (\d+) (\d+) \(MAME frame (\d+)\)", line)
        if m:
            shots.append((int(m.group(1)), int(m.group(2))))
    return cams, water, shots


def main(argv):
    out = None
    rows = (80, 107)
    if "--out" in argv:
        i = argv.index("--out"); out = argv[i + 1]; argv = argv[:i] + argv[i + 2:]
    if "--rows" in argv:
        i = argv.index("--rows"); a, b = argv[i + 1].split("-"); rows = (int(a), int(b)); argv = argv[:i] + argv[i + 2:]
    fdir, rdir, addr = argv[0], argv[1], argv[2].lower().replace("0x", "")
    t = sway_table()
    R = np.arange(rows[0], rows[1] + 1)
    bases = sorted(set(p[:-5] for p in glob.glob(os.path.join(fdir, "a*_frame_f*.wram"))))
    if not bases:
        sys.exit("no frames")
    vram0 = open(bases[0] + ".vram", "rb").read()
    cg0 = open(bases[0] + ".cgram", "rb").read()
    col2, op2 = layer(vram0, cg0, ppu(bases[0])["bg1"])          # BG2's tilemap (static in area 13)
    H2, W2 = op2.shape

    # FF2: absolute BG2 x per line (k = line & 7): measured on the screen, $DC6F of this frame's dump and the one before
    print("# FF2: frame, phase, $2036, $DC6F + 2k of this frame | of the frame before, measured (absolute), match, equal px")
    ff2 = []
    prev_dc = None
    for base in bases:
        f = int(re.search(r"_f(\d+)$", base).group(1))
        w = open(base + ".wram", "rb").read()
        p = (w[0xADC8] & 0x3E) >> 1
        h2, v2 = w16(w, 0x2036), w16(w, 0x2038)
        dc = tuple(w16(w, 0xDC6F + 2 * k) for k in range(8))
        shot = (np.asarray(Image.open(os.path.join(fdir, f"f{f:06d}.png")).convert("RGB")).astype(np.int16) >> 4) * 17
        meas, eq_px = {}, 0
        for r in R:
            L = v2 + 1 + r
            ref = (col2[L % H2].astype(np.int16), op2[L % H2])
            eq, s = measure(shot[r], ref, lambda s: h2 + s + np.arange(256), 4)
            if eq >= 24:
                meas[L & 7] = meas.get(L & 7, []) + [h2 + s]
                eq_px += eq
        mk = tuple(max(set(meas[k]), key=meas[k].count) if k in meas else None for k in range(8))
        ok_now = all(mk[k] is None or mk[k] == dc[k] for k in range(8))
        ok_prev = prev_dc is not None and all(mk[k] is None or mk[k] == prev_dc[k] for k in range(8))
        match = "this" if ok_now and not ok_prev else "before" if ok_prev and not ok_now else "both" if ok_now else "neither"
        ff2.append((f, p, tuple(None if m is None else m - h2 for m in mk), match))
        print(f"{f}\tp {p:2d}\t{h2}\t{dc} | {prev_dc}\tmeasured {mk}\t{match}\t{eq_px}")
        prev_dc = dc

    # the build: absolute x (Stats.cam_copy[2] + the sway of water_lines.phase) of this boot frame and the one before
    cams, water, shots = run_log(rdir, addr)
    snaps = sorted(glob.glob(os.path.join(rdir, "snap", "*", "*.png")))
    print("# build: boot frame, phase, h2, expected (this | before), measured (absolute), match, equal px / compared px")
    ours = []
    for n, b in shots:
        if n >= len(snaps) or b not in cams or b not in water or b - 1 not in cams or b - 1 not in water:
            continue
        p, pp = water[b][18], water[b - 1][18]
        h, v, h2, v2 = cams[b]
        snap = np.asarray(Image.open(snaps[n]).convert("RGB")).astype(np.int16)
        exp = tuple(h2 + e for e in expected(t, p))
        prev = tuple(cams[b - 1][2] + e for e in expected(t, pp))
        meas, eq_px, n_px = {}, 0, 0
        X = np.arange(384)
        for r in R:
            L = v2 + 1 + r
            ref = (col2[L % H2].astype(np.int16), op2[L % H2])
            eq, s = measure(snap[r], ref, lambda s: ((3 * h2) // 2 + X) * 2 // 3 + s, 4)
            if eq >= 24:
                meas[L & 7] = meas.get(L & 7, []) + [h2 + s]
                eq_px += eq
                xs = (((3 * h2) // 2 + X) * 2 // 3 + s) % W2
                n_px += int(op2[L % H2][xs].sum())
        mk = tuple(max(set(meas[k]), key=meas[k].count) if k in meas else None for k in range(8))
        ok_now = all(mk[k] is None or mk[k] == exp[k] for k in range(8))
        ok_prev = all(mk[k] is None or mk[k] == prev[k] for k in range(8))
        match = "this" if ok_now and not ok_prev else "before" if ok_prev and not ok_now else "both" if ok_now else "neither"
        ours.append((b, p, tuple(None if m is None else m - h2 for m in mk), match, n))
        print(f"{b}\tp {p:2d}\t{h2}\t{exp} | {prev}\tmeasured {mk}\t{match}\t{eq_px}/{n_px}")

    for name, seq in (("FF2", ff2), ("build", ours)):
        ch = [(x[0], x[1]) for i, x in enumerate(seq) if i and x[2] != seq[i - 1][2]]
        print(f"# {name}: the measured pattern changes at (frame, phase): {ch}")
        print(f"# {name}: match counts: " + ", ".join(f"{k} {sum(1 for x in seq if x[3] == k)}" for k in ("this", "both", "before", "neither")))

    if out:
        os.makedirs(out, exist_ok=True)
        by_p = {}
        for f, p, mk, _ in ff2:
            by_p.setdefault(p, f)
        for b, p, mk, _, n in ours:
            f = by_p.get(p)
            if f is None:
                continue
            a = Image.open(os.path.join(fdir, f"f{f:06d}.png")).convert("RGB").resize((448, 336), Image.NEAREST)
            c = Image.open(snaps[n]).convert("RGB").resize((448, 336), Image.NEAREST)
            pic = Image.new("RGB", (896, 672), (0, 0, 0))
            pic.paste(a, (0, 168)); pic.paste(c, (448, 168))
            pic.save(os.path.join(out, f"b{b:06d}_p{p:02d}_ff2f{f}.png"))


if __name__ == "__main__":
    main(sys.argv[1:])
