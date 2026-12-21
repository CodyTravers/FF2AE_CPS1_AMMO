"""Per area: the sandbox's play load (per mille of a frame) from a LOAD_LOG=0 run's log: frames, average, maximum,
frames over the budget (BUDGET, default 700: the target is the 12 MHz 89626A-4 DASH A-board, about 1.355
times MAME with the same one-wait PAL and video DMA as JTCPS1, which runs at 10 MHz and 1.626 times MAME; a frame over
about 738 in MAME overruns on the board), frames over the strict line (STRICT, default 650), frames at 950 or more, frames at 1000, and the
vblanks dropped while the area played (the status lines' running count, by their area column), and the run's total.

usage: [BUDGET=n] python3 -I load_by_area.py <run dir>...
"""
import os
import sys
from collections import defaultdict

budget = int(os.environ.get("BUDGET", "700"))
strict = int(os.environ.get("STRICT", "650"))
for d in sys.argv[1:]:
    per = defaultdict(list)
    drop_area = defaultdict(int)
    dropped = 0
    cols = None
    for line in open(os.path.join(d, "sandbox_log.tsv")):
        f = line.rstrip("\n").split("\t")
        if f[0] == "mame_frame":
            cols = {n: i for i, n in enumerate(f)}
        elif f[0] == "load" and len(f) >= 6 and f[5] == "0":
            per[int(f[4])].append(int(f[3]))
        elif f[0].isdigit() and len(f) > 6:
            now = int(f[6])
            if now > dropped and cols and "area" in cols and len(f) > cols["area"]:
                drop_area[int(f[cols["area"]])] += now - dropped
            dropped = max(dropped, now)
    print(f"# {d}: dropped vblanks {dropped}")
    for a, v in sorted(per.items()):
        print(f"area {a}: {len(v)} play frames, load avg {sum(v) / len(v):.1f}, max {max(v)}, "
              f"frames > {budget}: {sum(1 for x in v if x > budget)}, frames > {strict}: {sum(1 for x in v if x > strict)}, frames >= 950: {sum(1 for x in v if x >= 950)}, "
              f"frames >= 1000: {sum(1 for x in v if x >= 1000)}, dropped {drop_area.get(a, 0)}")
