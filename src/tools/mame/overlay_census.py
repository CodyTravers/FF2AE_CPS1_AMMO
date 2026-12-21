"""FF2's playfield overlays (BG3 below the HUD: the GO sign, the bonus stages' messages, ...) against what the
sandbox draws on scroll1 there, area by area.

usage: python3 -I overlay_census.py <assets dir> --ff2 <record_go.sh dir> [--dumps] [--ours <OVERLAY_LOG file>]...

FF2, the GO sign: captures/record_go.sh's watch logs of the chain's own game, every $82:9AD5 call (X = entry:
0 GO, $18 right, $30 down, $48 up arrow, $60 blank) at the position $D62B holds (BG3 word), the area from the
segment's frames.tsv. An event is the run of calls at one position from the first draw to its blank: FF2's is
GO / arrow alternating every 16 frames, six draws, the blank 15 frames after the last (a step a frame longer
is accepted: a lag frame, FF2's frame count is the emulator's).

--dumps: every BG3 word below the HUD (rows 4-23) in the chain's Mesen dumps (captures/stages_2p/seg*/dumps),
by area and kind: GO (tiles $E4-$FC), the bonus messages (rows 7-8 of areas 6 and 11), the title card's rows
(21-23 in an area's start / set dumps) and anything else ("other": an overlay no kind here covers).

Ours (tools/mame/sandbox.lua OVERLAY_LOG): scroll1's cells over the playfield as drawn; each GO place's 3 x 6
cells matched against the assets' go_cells (cards_assets.c) per frame, giving the same events. Cells that are
neither blank, GO nor a bonus message are counted as "other" per area.

A check: for every area FF2 shows a GO variant (place, arrow) in, ours must show it too when our run played
that area (played to its end: a later area follows in the log); an area ours played without any GO while FF2's had some is a FAIL (a build that never draws the
sign fails every area). Every event of ours must have FF2's shape (entries, 16-frame steps, the blank).
"""
import glob
import os
import re
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
ENTRY = {0: "GO", 1: "right", 2: "down", 3: "up", 4: "blank"}
PLACES = {0x19A: (16, 47), 0x28E: (24, 29), 0x0AE: (9, 29)}   # BG3 word offset -> scroll1 row, column
SHAPE = [0, None, 0, None, 0, None, 4]                          # None: the place's arrow
STEPS = [16, 16, 16, 16, 16, 15]


def ff2_go(d):
    """[(area, frame, offset, entry)] from record_go.sh's segments"""
    out, pos = [], None                                   # the position carries over into the next segment
    for seg in sorted(glob.glob(os.path.join(d, "seg*")), key=lambda p: int(p.rsplit("seg", 1)[1])):
        areas = {}
        fr = os.path.join(seg, "frames.tsv")
        if os.path.exists(fr):
            for line in open(fr):
                f = line.split("\t")
                if f[0].isdigit():
                    areas[int(f[0])] = int(f[1])
        w = os.path.join(seg, "watch.txt")
        if not os.path.exists(w):
            continue
        lo = None
        for line in open(w):
            f = line.split()
            if f[0] == "W":
                if f[2].endswith("d62b"):
                    lo = int(f[3], 16)
                elif f[2].endswith("d62c") and lo is not None:
                    pos = (int(f[3], 16) << 8 | lo) - 0x4C00
            elif f[0] == "X" and pos is not None:
                fr_ = int(f[1])
                out.append((areas.get(fr_, areas.get(fr_ - 1, -1)), fr_, pos, int(f[4], 16) // 0x18))
    return sorted(set(out), key=lambda c: c[1])        # segments overlap by a few frames


def events(calls):
    """calls [(area, frame, offset, entry)] -> events [(area, offset, [(frame, entry)])]: a draw at a place
    starts one, its blank ends it"""
    ev, cur = [], {}
    for a, f, o, e in calls:
        if e == 4:
            if o in cur:
                cur[o][2].append((f, e))
                ev.append(cur.pop(o))
            continue
        if o not in cur:
            cur[o] = (a, o, [])
        cur[o][2].append((f, e))
    ev += cur.values()
    return sorted(ev, key=lambda x: x[2][0][0])


def shape_ok(e):
    o, seq = e[1], e[2]
    arrow = {0x19A: 1, 0x28E: 2, 0x0AE: 3}.get(o)
    want = [arrow if x is None else x for x in SHAPE]
    if [s for _, s in seq] != want:
        return f"entries {[ENTRY[s] for _, s in seq]}"
    steps = [b[0] - a[0] for a, b in zip(seq, seq[1:])]
    if any(not (s <= t <= s + 1) for s, t in zip(STEPS, steps)):
        return f"steps {steps}"
    return ""


def go_cells(assets):
    c = open(os.path.join(assets, "cards_assets.c")).read()
    m = re.search(r"go_cells\[\d+\] = \{([^}]*)\}", c)
    if not m:
        raise SystemExit("no go_cells in the assets (build_stage_cards.py --go)")
    v = [int(x, 16) for x in re.findall(r"0x[0-9a-f]+", m.group(1))]
    return [[[(v[((e * 3 + r) * 6 + k) * 2], v[((e * 3 + r) * 6 + k) * 2 + 1]) for k in range(6)] for r in range(3)]
            for e in range(5)]


def car_codes(assets):
    c = open(os.path.join(assets, "cards_assets.c")).read()
    m = re.search(r"car_text_cells\[\d+\] = \{([^}]*)\}", c)
    v = [int(x, 16) for x in re.findall(r"0x[0-9a-f]+", m.group(1))] if m else []
    return set(v[0::2])


def ours_go(path, cells, car):
    """the overlay log -> (calls as ff2_go gives them, areas seen, other cells by area)"""
    grid, calls, seen, other = {}, [], set(), {}
    shown = {o: 4 for o in PLACES}
    blank = cells[4][0][0]
    last = None

    def frame_done(f, a):
        for o, (r0, c0) in PLACES.items():
            got = [[grid.get((r0 + r, c0 + k), blank) for k in range(6)] for r in range(3)]
            e = next((e for e in range(5) if got == cells[e]), None)
            if e is None:
                e = -1
            if e != shown[o]:
                if e >= 0:
                    calls.append((a, f, o, e))
                shown[o] = e
    go_rc = {(r0 + r, c0 + k) for r0, c0 in PLACES.values() for r in range(3) for k in range(6)}
    for line in open(path):
        f = line.split("\t")
        b, a, r, c, code, attr = int(f[0]), int(f[1]), int(f[2]), int(f[3]), int(f[4], 16), int(f[5], 16)
        if last is not None and b != last[0]:
            frame_done(*last)
        if last is not None and a != last[1]:
            seen.add(last[1])                                  # an area ours played to its end
        last = (b, a)
        grid[(r, c)] = (code, attr)
        if (r, c) not in go_rc and code != blank[0] and code not in car and r not in (11, 12):
            other[a] = other.get(a, 0) + 1
    if last:
        frame_done(*last)
    return calls, seen, other


def dumps_census():
    kinds = {}
    for f in sorted(glob.glob(os.path.join(ROOT, "captures/stages_2p/seg*/dumps/*.vram"))):
        name = os.path.basename(f)
        a = int(name[1:3])
        v = open(f, "rb").read()
        for r in range(4, 24):
            for c in range(32):
                p = (0x4C00 + r * 32 + c) * 2
                w = v[p] | v[p + 1] << 8
                t = w & 0x3FF
                if not t:
                    continue
                if 0xE4 <= t <= 0xFC:
                    k = "GO"
                elif r in (7, 8) and a in (6, 11):
                    k = "bonus message"
                elif r >= 21 and ("_start_" in name or "_set_" in name):
                    k = "title card"
                else:
                    k = f"other (rows {r})"
                kinds.setdefault(a, {}).setdefault(k, set()).add(name.rsplit("_f", 1)[1].split(".")[0])
    return kinds


def main():
    args = sys.argv[1:]
    assets = args[0]
    ff2_dir = args[args.index("--ff2") + 1]
    ours = [args[i + 1] for i, v in enumerate(args) if v == "--ours"]
    fe = events(ff2_go(ff2_dir))
    by_area = {}
    for e in fe:
        by_area.setdefault(e[0], {"ff2": [], "ours": []})["ff2"].append(e)
    bad = [e for e in fe if shape_ok(e)]
    print(f"FF2 (the chain's game, {ff2_dir}): {len(fe)} GO events, {len(fe) - len(bad)} of FF2's own shape")
    for e in bad:
        print(f"  FF2 area {e[0]} frame {e[2][0][0]}: {shape_ok(e)} (a run cut by the segment's end or an area end)")
    fail = 0
    if ours:
        cells, car = go_cells(assets), car_codes(assets)
        seen, other = set(), {}
        for path in ours:
            calls, s, o = ours_go(path, cells, car)
            seen |= s
            for k, n in o.items():
                other[k] = other.get(k, 0) + n
            oe = events(calls)
            for e in oe:
                by_area.setdefault(e[0], {"ff2": [], "ours": []})["ours"].append(e)
            ob = [e for e in oe if shape_ok(e)]
            print(f"ours ({path}): {len(oe)} GO events, {len(oe) - len(ob)} of FF2's shape")
            for e in ob:
                print(f"  ours area {e[0]} boot frame {e[2][0][0]}: {shape_ok(e)}")
        print("\narea | FF2 events (place: arrow) | ours | verdict")
        for a in sorted(by_area):
            if a < 0:
                continue
            fv = sorted({(e[1], ENTRY[e[2][1][1]] if len(e[2]) > 1 else "?") for e in by_area[a]["ff2"]})
            ov = sorted({(e[1], ENTRY[e[2][1][1]] if len(e[2]) > 1 else "?") for e in by_area[a]["ours"]})
            fs = ", ".join(f"${0x4C00 + o:04X}: {k}" for o, k in fv) or "-"
            os_ = ", ".join(f"${0x4C00 + o:04X}: {k}" for o, k in ov) or "-"
            missing = [v for v in fv if v[0] not in {o for o, _ in ov}]
            if not fv:
                verdict = "ours only (another game)" if ov else ""
            elif a not in seen:
                verdict = "not played to its end by ours"
            elif missing:
                verdict = "FAIL: " + ", ".join(f"${0x4C00 + o:04X}" for o, _ in missing) + " never drawn"
                fail += 1
            else:
                verdict = "ok"
            print(f"{a:4d} | {len(by_area[a]['ff2'])} ({fs}) | {len(by_area[a]['ours'])} ({os_}) | {verdict}")
        if other:
            print("\nours, other cells over the playfield (not blank, GO or a bonus message) by area: "
                  + ", ".join(f"{a}: {n}" for a, n in sorted(other.items())))
    if "--dumps" in args:
        print("\nFF2's BG3 below the HUD in the chain's dumps (area: kind, dumps):")
        for a, ks in sorted(dumps_census().items()):
            print(f"  area {a}: " + "; ".join(f"{k} {len(v)}" for k, v in sorted(ks.items())))
    if fail:
        print(f"\nFAIL: {fail} areas")
        sys.exit(1)


if __name__ == "__main__":
    main()
