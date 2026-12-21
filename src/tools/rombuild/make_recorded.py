"""Write the recorded run measurements the asset chain reads into committed text tables
(tools/rombuild/recorded/, formats in tools/convert/recorded.py), from the recordings they came from, and
check that each table gives the converters exactly what the recording gave them. Development only: the
chain (tools/build/build_assets.sh) reads the tables, not the recordings.

usage: python3 -I make_recorded.py <table dir> [--root <dir holding out/ and captures/>]
           [--bots <asset folder holding later_bot*.txt>]

Tables written (inputs relative to --root, default this tree):
  scan_stage1.tsv, scan_knife_pickup.tsv     out/sprite_scan/stage1.pickle, knife_pickup.pickle (stage 1)
  scan_stage23.tsv, scan_stage4on.tsv        out/m3b_scan/stage23.pickle, out/m3c_scan/stage4on.pickle
  bgcopy_stage1.txt                          out/bot/bgcopy.txt: our bot's stage 1 block copies (bot_host BGCOPY=1),
                                             each copy once, first-seen order
  later_bots/later_bot*.txt                  the later areas' bot logs (bot_host MISSCHECK=1 BGCOPY=1) of --bots
                                             (default out/hj_assets_2p_lw: the shipped folder's 16 logs): their
                                             bgcopy lines, each copy once a log, and their MISSING lines
  later_areas.tsv                            out/stage_budget (measure_stages.py over captures/stages_2p): camera
                                             ranges, colour-state camera positions, the chain's block copies, the
                                             mode-2 camera offsets of the areas build_later_areas.py merges
"""
import glob
import json
import os
import pickle
import re
import sys
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(HERE, "..", "convert"))
import recorded  # noqa: E402

SCANS = [("scan_stage1.tsv", "out/sprite_scan/stage1.pickle"),
         ("scan_knife_pickup.tsv", "out/sprite_scan/knife_pickup.pickle"),
         ("scan_stage23.tsv", "out/m3b_scan/stage23.pickle"),
         ("scan_stage4on.tsv", "out/m3c_scan/stage4on.pickle")]
MISSING = re.compile(r"MISSING (frame key [0-9a-f]{8}|palette id [0-9a-f]{2} in area \d+)")


def same_counters(a, b):
    return all(type(a[k]) is Counter and list(a[k].items()) == list(b[k].items()) for k in ("frames", "pals", "keys", "stats"))


def scans(root, tdir):
    for name, src in SCANS:
        d = pickle.load(open(os.path.join(root, src), "rb"))
        t = os.path.join(tdir, name)
        recorded.dump_scan(d, t, [f"sprite scan (tools/convert/sprite_scan.py) {src}: FF2's draws counted in the "
                                  "recordings; tools/convert/recorded.py has the format"])
        if not same_counters(recorded.load_scan(t), d):
            raise SystemExit(f"{name}: the table does not give the pickle's counters")
        print(f"{name}: " + ", ".join(f"{k} {len(d[k])}" for k in ("frames", "pals", "keys", "stats")))


def bot_log(src, dst, head):
    """bgcopy lines (each copy once: fields 1-9) and MISSING lines of a bot_host log, in order"""
    seen, rows = set(), [f"# {h}" for h in head]
    for line in open(src):
        f = line.split()
        if f and f[0] == "bgcopy":
            k = tuple(f[1:10])
            if len(f) >= 10 and k not in seen:
                seen.add(k)
                rows.append(line.rstrip("\n"))
        elif MISSING.search(line):
            rows.append(line.rstrip("\n"))
    open(dst, "w").write("\n".join(rows) + "\n")


def misses(path):
    t = open(path).read()
    return (re.findall(r"MISSING palette id ([0-9a-f]{2}) in area (\d+)", t), re.findall(r"MISSING frame key ([0-9a-f]{8})", t))


def bots(root, tdir, bots_dir):
    import build_stage_assets as bsa
    import build_later_areas as bla
    src = os.path.join(root, "out", "bot", "bgcopy.txt")
    dst = os.path.join(tdir, "bgcopy_stage1.txt")
    bot_log(src, dst, ["our bot's stage 1 block copies (tools/bot/bot_host.c BGCOPY=1, out/bot/bgcopy.txt):",
                       "bgcopy <area> <src_x> <src_y> <dst_x> <dst_y> <width> <rows> <keep> <layer> <step>, each copy once"])
    if bsa.read_copies(src) != bsa.read_copies(dst):
        raise SystemExit("bgcopy_stage1.txt: not the log's copies")
    print(f"bgcopy_stage1.txt: {sum(1 for l in open(dst) if l.startswith('bgcopy'))} copies")
    os.makedirs(os.path.join(tdir, "later_bots"), exist_ok=True)
    logs = sorted(glob.glob(os.path.join(bots_dir, "later_bot*.txt")))
    if len(logs) < 16:                           # the shipped build's 16 (a fresh chain folder holds none)
        raise SystemExit(f"{bots_dir}: {len(logs)} later_bot*.txt logs, want the shipped build's 16")
    outs = []
    for p in logs:
        d = os.path.join(tdir, "later_bots", os.path.basename(p))
        bot_log(p, d, [f"later areas' bot log {os.path.basename(p)} (tools/bot/bot_host.c MISSCHECK=1 BGCOPY=1, "
                       "tools/build/build_assets.sh): its bgcopy lines (each copy once) and MISSING lines"])
        if misses(p) != misses(d):
            raise SystemExit(f"{d}: not the log's misses")
        outs.append(d)
    for a in range(3, 23):                       # read_copies over the logs (no chain copies) and the order check
        if bla.read_copies([], a, logs) != bla.read_copies([], a, outs):
            raise SystemExit(f"later_bots: area {a}'s copies differ")
        r1, r2 = [], []
        bla.kept_order_check(logs, a, bla.read_copies([], a, logs), r1)
        bla.kept_order_check(outs, a, bla.read_copies([], a, outs), r2)
        if r1 != r2:
            raise SystemExit(f"later_bots: area {a}'s order check differs")
    print(f"later_bots: {len(outs)} logs")


def later(root, tdir):
    import build_later_areas as bla
    budget = os.path.join(root, "out", "stage_budget")
    inv = json.load(open(os.path.join(budget, "inventory.json")))
    rows = ["# the later areas' recorded measurements (tools/convert/recorded.py has the format): camera ranges and",
            "# colour-state camera positions from measure_stages.py's inventory of captures/stages_2p, FF2's block copies",
            "# ($80:A340) from the segments' bgcopy.tsv in game order, the mode-2 camera offsets (frames.tsv) of the",
            "# areas build_later_areas.py merges"]
    want = {}
    for a in sorted(int(k) for k in inv):
        x = inv[str(a)]
        segs = [os.path.join(root, s) if not os.path.isabs(s) else s for s in x["segs"]]
        sts = pickle.load(open(os.path.join(budget, "maps", f"area{a:02d}", "states.pickle"), "rb"))
        copies = bla.read_copies(segs, a, [])
        offs = Counter((f[3] - f[1], f[4] - f[2]) for f in bla.read_frames(segs, a) if f[5] == 2) \
            if bla.SPEC.get(a, {}).get("merge") else Counter()
        want[a] = (dict(cam_x=x["cam_x"], cam_y=x["cam_y"], cam2_x=x["cam2_x"], cam2_y=x["cam2_y"]),
                   [(cx, cy) for cx, cy, _ in sts], copies, offs)
        rows.append(f"cam\t{a}\t" + "\t".join(str(v) for k in ("cam_x", "cam_y", "cam2_x", "cam2_y") for v in x[k]))
        rows += [f"state\t{a}\t{cx}\t{cy}" for cx, cy, _ in sts]
        rows += [f"copy\t{a}\t" + "\t".join(str(v) for v in c) for c in copies]
        rows += [f"offset\t{a}\t{dx}\t{dy}\t{n}" for (dx, dy), n in offs.items()]
    t = os.path.join(tdir, "later_areas.tsv")
    open(t, "w").write("\n".join(rows) + "\n")
    rec = recorded.load_later(t)
    for a, (cam, sts, copies, offs) in want.items():
        r = rec[a]
        if r["cam"] != cam or r["states"] != sts or bla.read_copies([], a, [], r["copies"]) != copies \
                or list(Counter(r["offsets"]).items()) != list(offs.items()):
            raise SystemExit(f"later_areas.tsv: area {a} differs from the recordings")
    print(f"later_areas.tsv: {len(want)} areas, {sum(len(w[2]) for w in want.values())} copies, "
          f"{sum(len(w[1]) for w in want.values())} colour states")


def main():
    args = sys.argv[1:]
    tdir = args[0]
    root = args[args.index("--root") + 1] if "--root" in args else ROOT
    bots_dir = args[args.index("--bots") + 1] if "--bots" in args else os.path.join(root, "out", "hj_assets_2p_lw")
    os.makedirs(tdir, exist_ok=True)
    os.chdir(root)                               # the inventory's paths are relative to the tree
    scans(root, tdir)
    bots(root, tdir, bots_dir)
    later(root, tdir)


if __name__ == "__main__":
    main()
