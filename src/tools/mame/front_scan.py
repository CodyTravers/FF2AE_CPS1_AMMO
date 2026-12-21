"""Where a fighter could be hidden wrongly: the converted street's front pixels (the pixels CPS-1 draws over
the sprites while the level's sprite priority is 2) against FF2's BG1 / BG2 high-priority pixels, at every
Mesen dump of the areas (docs/stage_art_budget.md's inventory; measure_stages.py's out/stage_budget).

usage: python3 -I front_scan.py <budget dir> <areas, e.g. 3,4,5> [--vram]

Ours: build_later_areas.Area.street_pixel at each screen pixel of the dump's camera (FF2's x, widened as the
build widens it; the back layer's high pixels merged where the area merges them), the stage map with the
block copies FF2 made before the dump applied in the order it made them (the chain's bgcopy.tsv: a copy
shows until a later one covers it). FF2: its VRAM tilemaps at the dump's scroll (BG1 or BG2 high priority,
an opaque pixel). Lines 32-199 (FF2's playfield below the HUD). Per dump: pixels where ours is front and
FF2's is not (a fighter hidden that FF2 shows) and the reverse (shown where FF2 hides it), with their
extent. A dump whose level draws at priority 3 ($2030 = $3000: the car, area 5's shutter) counts nothing
(neither side covers a sprite drawn at the level's priority). --vram: ours from the dump's own VRAM words instead of the map and copies (a check of the
conversion's priority rule alone). An area whose back layer is drawn over the sprites (order back_over_sprites:
area 17's rain) counts the back layer's pixels as front too.
"""
import glob
import json
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "convert"))
import snap_compare as sc  # noqa: E402
import build_later_areas as bla  # noqa: E402

ROWS = range(32, 200)


def copies_before(ar, frame):
    out = []
    for d in ar.segs:
        p = os.path.join(d, "bgcopy.tsv")
        if not os.path.exists(p):
            continue
        for line in open(p):
            f = line.split()
            if len(f) >= 11 and f[0] == "bgcopy" and int(f[1]) == ar.a:
                v = [int(x) for x in f[2:11]]
                if v[8] < frame:
                    out.append((v[8], (v[0], v[1], v[2], v[3], v[4], v[5], 1 if v[7] & 0xFF else 0, v[6])))
    return [c for _, c in sorted(out)]


def extent(m):
    if not m.any():
        return ""
    xs, ys = np.nonzero(m.any(0))[0], np.nonzero(m.any(1))[0]
    return f" at x {xs.min()}-{xs.max()} y {ROWS[0] + ys.min()}-{ROWS[0] + ys.max()}"


def main():
    budget, areas = sys.argv[1], [int(a) for a in sys.argv[2].split(",")]
    use_vram = "--vram" in sys.argv
    inv = json.load(open(os.path.join(budget, "inventory.json")))
    total = [0, 0]
    for a in areas:
        ar = bla.Area(a, inv, budget, [])
        for b in inv[str(a)]["dump_list"]:
            frame = int(b.rsplit("_f", 1)[1])
            w = open(b + ".wram", "rb").read()
            g = lambda o: w[o] | (w[o + 1] << 8)
            h, v, h2, v2 = ((g(o) ^ 0x8000) - 0x8000 for o in (0x2032, 0x2034, 0x2036, 0x2038))   # signed (area 10's y -1)
            st = max([i for i, (cx, _) in enumerate(ar.states) if cx <= h] or [0])
            vram, cg, regs = open(b + ".vram", "rb").read(), open(b + ".cgram", "rb").read(), sc.ppu(b)
            if (h - int(regs["bg0"]["hs"])) % 1024 or (v - int(regs["bg0"]["vs"])) % 1024:
                print(f"area {a} {os.path.basename(b)} cam {h},{v}: skipped (BG1's scroll registers "
                      f"{regs['bg0']['hs']},{regs['bg0']['vs']} are not this camera)", flush=True)
                continue
            (c0, p0), (c1, p1) = sc.layer(vram, cg, regs["bg0"]), sc.layer(vram, cg, regs["bg1"])
            L, X = np.arange(ROWS[0], ROWS[-1] + 1), np.arange(256)
            ys, xs = v + 1 + L, h + X
            f0 = p0[(ys % p0.shape[0])[:, None], (xs % p0.shape[1])[None, :]]
            f1 = p1[((v2 + 1 + L) % p1.shape[0])[:, None], ((h2 + X) % p1.shape[1])[None, :]]
            ff = (f0 == 2) | (f1 == 2)
            words = {}
            if use_vram:            # the dump's tilemap words over the map, both layers
                for Ly, (reg, (sx, sy)) in enumerate(((regs["bg0"], (h, v)), (regs["bg1"], (h2, v2)))):
                    m = int(reg["map"])
                    dw = reg["dw"] == "true"
                    for ty in range((sy + 1) >> 3, ((sy + 225) >> 3) + 1):
                        for tx in range(sx >> 3, ((sx + 256) >> 3) + 1):
                            vx, vy = tx % (64 if dw else 32), ty % 32
                            o = ((m + (vx // 32) * 0x400 + vy * 32 + vx % 32) * 2) & 0xFFFF
                            words[(Ly, tx, ty)] = vram[o] | (vram[o + 1] << 8)
            else:
                for c in copies_before(ar, frame):
                    t, _ = bla.copy_tiles(ar, c)
                    words.update(t)
            pal, cache = ar.states[st][1], {}
            ours = np.zeros(ff.shape, bool)
            top = ar.spec.get("order") == "back_over_sprites"   # scroll3 over the sprites: all its pixels cover them
            for i, wy in enumerate(ys):
                for j, wx in enumerate(xs):
                    p = ar.street_pixel(int(wx), int(wy), words, pal, cache)
                    ours[i, j] = bool(p) and p[4] == 255
                    if top and not ours[i, j]:
                        bx = h2 + j
                        q = ar.back_pixel(int(bx % ar.loop if ar.loop else bx), int(v2 + 1 + L[i]), words, pal, cache)
                        ours[i, j] = q is not None
            if (g(0x2030) & 0x3000) == 0x3000:    # the level's sprites at priority 3: nothing covers them on the
                ff[:] = False                      # SNES, the CPS-B masks are cleared in the build (later.c)
                ours[:] = False
            bad, miss = ours & ~ff, ff & ~ours
            total[0] += int(bad.sum()); total[1] += int(miss.sum())
            print(f"area {a} {os.path.basename(b)} cam {h},{v} back {h2},{v2} mode {g(0xAB5E)}: ours front, FF2 not "
                  f"{int(bad.sum())} px{extent(bad)}; FF2 front, ours not {int(miss.sum())} px{extent(miss)}", flush=True)
    print(f"# total: ours front where FF2 is not {total[0]} px, FF2 front where ours is not {total[1]} px")


if __name__ == "__main__":
    main()
