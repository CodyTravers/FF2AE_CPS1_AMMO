"""The recorded run measurements the asset chain reads, as committed text tables (tools/rombuild/recorded/,
written by tools/rombuild/make_recorded.py): numbers about how FF2 (or our bot on our engine) ran, no
pixels and no ROM bytes.

Sprite scans (tables make_recorded.py writes from sprite_scan.py's pickles): which graphics address and frame entry FF2 drew, how often, the
palette ids per area and the graphics address per object kind. One row per counter entry, in the counter's
order (the converters depend on it: codes are given in first-seen order):

    frames <addr> <entry> <kind> <count>
    pals   <kind> <palette id> <type> <area> <count>
    keys   <descriptor> <type> <kind> <addr> <count>
    stats  <text> <count>

fields tab-separated, integers in decimal; lines starting with # are comments.

Later areas (build_later_areas.py --recorded): per area, from the stage 2-6 recordings
(captures/stages_2p: frames.tsv, bgcopy.tsv) and measure_stages.py's inventory:

    cam     <area> <cam_x lo> <cam_x hi> <cam_y lo> <cam_y hi> <cam2_x lo> <cam2_x hi> <cam2_y lo> <cam2_y hi>
    state   <area> <camera x> <camera y>                                 (a colour state, in order)
    copy    <area> <src_x> <src_y> <dst_x> <dst_y> <width> <rows> <layer> <keep>
                                                                         (FF2's block copies, distinct, in game order)
    offset  <area> <cam2_x - cam_x> <cam2_y - cam_y> <frames>            (mode-2 frames per camera offset, first-seen order)
"""
from collections import Counter

SCAN_FIELDS = {"frames": 3, "pals": 4, "keys": 4}


def load_scan(path):
    """A sprite scan: dict of Counters (frames, pals, keys, stats), from a table."""
    out = {k: Counter() for k in ("frames", "pals", "keys", "stats")}
    for line in open(path):
        if not line.strip() or line.startswith("#"):
            continue
        f = line.rstrip("\n").split("\t")
        if f[0] == "stats":
            out["stats"][f[1]] = int(f[2])
        else:
            n = SCAN_FIELDS[f[0]]
            if len(f) != n + 2:
                raise SystemExit(f"{path}: bad row {line!r}")
            out[f[0]][tuple(int(v) for v in f[1:n + 1])] = int(f[n + 1])
    return out


def dump_scan(scan, path, head=()):
    """Write a sprite scan as a table (the counters' order kept)."""
    rows = [f"# {h}" for h in head]
    for k in ("frames", "pals", "keys"):
        for key, n in scan[k].items():
            if len(key) != SCAN_FIELDS[k] or not all(isinstance(v, int) for v in key):
                raise SystemExit(f"scan {k}: unexpected key {key!r}")
            rows.append("\t".join([k] + [str(v) for v in key] + [str(n)]))
    for key, n in scan["stats"].items():
        if "\t" in key or "\n" in key:
            raise SystemExit(f"scan stats: unexpected key {key!r}")
        rows.append(f"stats\t{key}\t{n}")
    open(path, "w").write("\n".join(rows) + "\n")


def load_later(path):
    """The later areas' table: {area: dict(cam=dict(cam_x=[lo, hi], ...), states=[(x, y)], copies=[...],
    offsets=Counter)}"""
    out = {}

    def area(a):
        return out.setdefault(a, dict(cam=None, states=[], copies=[], offsets=Counter()))
    for line in open(path):
        if not line.strip() or line.startswith("#"):
            continue
        f = line.split()
        v = [int(x) for x in f[1:]]
        r = area(v[0])
        if f[0] == "cam":
            r["cam"] = dict(cam_x=v[1:3], cam_y=v[3:5], cam2_x=v[5:7], cam2_y=v[7:9])
        elif f[0] == "state":
            r["states"].append((v[1], v[2]))
        elif f[0] == "copy":
            r["copies"].append(tuple(v[1:9]))
        elif f[0] == "offset":
            r["offsets"][(v[1], v[2])] = v[3]
        else:
            raise SystemExit(f"{path}: bad row {line!r}")
    return out
