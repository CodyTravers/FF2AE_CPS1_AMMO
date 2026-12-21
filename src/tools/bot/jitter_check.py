"""Stick reversal jitter in the play bot's inputs: per player and axis, the reversals (left <-> right, up <-> down)
and how many came sooner than FRAMES frames after the direction before them was taken (the bot's stick rule,
game/sandbox/bot.c human_dirs, holds a direction at least BOT_HOLD 12 game steps and reverses after BOT_REACT 4
more, so its shortest reversal is 15 steps). Fails (exit 1) when any player's short reversals on either axis
exceed MAX.

usage: [FRAMES=n] [MAX=m] [AREAS=<MAME run dir>] python3 -I jitter_check.py <file>...

<file> is one of:
- a MAME input log (tools/mame/sandbox.lua INPUT_LOG, the recordings out/m3p_<name>.tsv): "boot frame, coins,
  starts, shell pads 1-3, game pads 1-3", a line per frame with any input (a missing frame: no input); the
  game pads are checked, by boot frame. AREAS=<run dir> (the recording's run, out/m3p_run_<name>, made with
  LOAD_LOG=0): its sandbox_log.tsv "load" lines give each frame's area for the per-area counts;
- tools/bot/bot_host PADS_OUT=<file>: "step, area, pads 1-3" at each change (by game step);
- tools/bot/bot_host DEMO_OUT=<file> (the attract's demo_pads.txt): a hex line of pads 3-1 per game step.
A frame with neither direction of an axis (or both) leaves that axis' last direction as it was, so a frame
without a game step (its pads 0 in the input log) does not split a held direction.
"""
import os
import sys
from collections import defaultdict

FRAMES = int(os.environ.get("FRAMES", "12"))
MAX = int(os.environ.get("MAX", "0"))
AXES = (("left/right", 0x01, 0x02), ("up/down", 0x04, 0x08))


def read_pads(path):
    """(frame, area or None, (p1, p2, p3)) at each frame a pad changes, and the format's name"""
    rows = []
    with open(path) as f:
        lines = f.read().split("\n")
    first = next((l for l in lines if l.strip()), "")
    if first.startswith("# pads"):                      # bot_host PADS_OUT
        for l in lines:
            if not l or l[0] == "#":
                continue
            v = [int(x) for x in l.split("\t")]
            rows.append((v[0], v[1], (v[2], v[3], v[4])))
        return rows, "bot_host PADS_OUT (game steps)"
    if first.startswith("players") or (len(first) == 6 and all(c in "0123456789abcdef" for c in first)):
        t = 0
        for l in lines:                                 # DEMO_OUT: a hex line per game step
            if len(l) == 6 and l != "digest":
                try:
                    p = int(l, 16)
                except ValueError:
                    continue
                rows.append((t, None, (p & 0xFF, (p >> 8) & 0xFF, (p >> 16) & 0xFF)))
                t += 1
        return rows, "demo pads (game steps)"
    last = -1                                           # the MAME input log: missing frames have no input
    for l in lines:
        v = l.split("\t")
        if len(v) != 9 or not v[0].isdigit():
            continue
        b = int(v[0])
        if b > last + 1:
            rows.append((last + 1, None, (0, 0, 0)))
        rows.append((b, None, (int(v[6]), int(v[7]), int(v[8]))))
        last = b
    return rows, "MAME input log (boot frames)"


def area_map(run_dir):
    """sorted (frame, area) from a LOAD_LOG=0 run's load lines"""
    out = []
    with open(os.path.join(run_dir, "sandbox_log.tsv")) as f:
        for line in f:
            if line.startswith("load\t"):
                v = line.split("\t")
                if len(v) >= 6:
                    out.append((int(v[2]), int(v[4])))
    out.sort()
    return out


def check(path):
    rows, kind = read_pads(path)
    amap = area_map(os.environ["AREAS"]) if os.environ.get("AREAS") else None
    ai = 0
    area = None
    # per player, axis: [the direction held (0, lo, hi), the frame it was taken, reversals, short ones, shortest]
    st = [[[0, 0, 0, 0, None] for _ in AXES] for _ in range(3)]
    short_area = defaultdict(int)                       # (player, axis, area): short reversals
    hist = defaultdict(int)                             # spacing of the short reversals
    seen = [False] * 3
    for t, a, pads in rows:
        if a is not None:
            area = a
        elif amap:
            while ai < len(amap) and amap[ai][0] <= t:
                area = amap[ai][1]
                ai += 1
        for p in range(3):
            if pads[p]:
                seen[p] = True
            for x, (_, lo, hi) in enumerate(AXES):
                d = pads[p] & (lo | hi)
                if d not in (lo, hi):
                    continue
                s = st[p][x]
                if d == s[0]:
                    continue
                if s[0]:                                # a reversal
                    gap = t - s[1]
                    s[2] += 1
                    s[4] = gap if s[4] is None else min(s[4], gap)
                    if gap < FRAMES:
                        s[3] += 1
                        short_area[(p, x, area)] += 1
                        hist[gap] += 1
                s[0] = d
                s[1] = t
    bad = False
    print(f"{path}: {kind}, {len(rows)} lines; a short reversal: under {FRAMES} frames after the direction before it")
    for p in range(3):
        if not seen[p]:
            continue
        parts = []
        for x, (name, _, _) in enumerate(AXES):
            s = st[p][x]
            parts.append(f"{name} {s[2]} reversals, {s[3]} short (shortest {s[4]})")
            if s[3] > MAX:
                bad = True
        print(f"  P{p + 1}: " + "; ".join(parts))
        for x, (name, _, _) in enumerate(AXES):
            per = sorted(((a, n) for (q, y, a), n in short_area.items() if q == p and y == x),
                         key=lambda v: -1 if v[0] is None else v[0])
            if per and (amap or any(a is not None for a, _ in per)):
                print(f"    {name} short by area: " + ", ".join(f"{a}: {n}" for a, n in per))
    if hist:
        print("  short reversals by frames: " + ", ".join(f"{g}: {hist[g]}" for g in sorted(hist)))
    print(f"  {'JITTER: over' if bad else 'ok: at most'} {MAX} short reversals per player and axis")
    return bad


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    bad = False
    for path in sys.argv[1:]:
        bad = check(path) or bad
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
