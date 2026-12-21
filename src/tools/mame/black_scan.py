"""Play frames whose playfield is mostly black where FF2's is not: a check for art that was never converted or
never loaded (a camera outside the converted map shows the blank tilemaps).

usage: python3 -I black_scan.py <video run dir> [--budget out/stage_budget] [--step 30] [--limit 0.25]

The run dir is a video_sandbox.sh scratch dir (sandbox.mp4, one video frame per MAME frame, and
sandbox_log.tsv). Every `step` frames the video frame's play rows (CPS-1 lines 48-215: below the HUD) are
taken at reduced size and the share of near-black pixels (every component below 24) is measured. A frame
counts when the log shows it in play (phase 0) in a stage area, at least 120 frames from an area switch
(the switches' own black frames), and its black share is above `limit` and above FF2's largest black share
over its shots of that area (inventory.json's shots, lines 32-199 of FF2's 224) plus 0.10. Prints the
flagged frames grouped into runs (first and last frame, area, the largest share) and a total; exit status 1
when any frame is flagged.
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
W, H = 192, 112                                   # the video decoded at this size (CPS-1's 384 x 224 halved)


def black_share(rows):
    return float((rows.max(axis=2) < 24).mean())


def ff2_area_black(budget):
    inv = json.load(open(os.path.join(budget, "inventory.json")))
    out = {}
    for a, x in inv.items():
        shots = x.get("shots")
        if isinstance(shots, str):
            shots = eval(shots, {})                   # the inventory keeps long lists as their repr
        best = 0.0
        for _, path in shots or []:
            p = path if os.path.isabs(path) else os.path.join(ROOT, path)
            if not os.path.exists(p):
                continue
            im = np.asarray(Image.open(p).convert("RGB"))
            best = max(best, black_share(im[32:200]))
        out[int(a)] = best
    return out


def main():
    args = sys.argv[1:]
    run = args[0]
    opt = {args[i]: args[i + 1] for i in range(1, len(args) - 1, 2)}
    step = int(opt.get("--step", 30))
    limit = float(opt.get("--limit", 0.25))
    ff2 = ff2_area_black(opt.get("--budget", os.path.join(ROOT, "out", "stage_budget")))
    log = {}
    hdr = None
    for line in open(os.path.join(run, "sandbox_log.tsv")):
        if line.startswith("#"):
            continue
        f = line.rstrip("\n").split("\t")
        if hdr is None:
            hdr = {k: i for i, k in enumerate(f)}
            continue
        if len(f) < len(hdr) or not f[0].isdigit():
            continue
        log[int(f[0])] = (int(f[hdr["area"]]), int(f[hdr["phase"]]))
    frames = sorted(log)
    switch, prev = [], None
    for k in frames:
        if log[k][0] != prev:
            switch.append(k)
            prev = log[k][0]

    def state(n):                                  # the log's row at or before frame n
        lo, hi = 0, len(frames) - 1
        while lo < hi:
            mid = (lo + hi + 1) // 2
            if frames[mid] <= n:
                lo = mid
            else:
                hi = mid - 1
        return log[frames[lo]]

    cmd = ["ffmpeg", "-loglevel", "error", "-i", os.path.join(run, "sandbox.mp4"), "-vf",
           f"select='not(mod(n\\,{step}))',scale={W}:{H}", "-vsync", "0", "-f", "rawvideo", "-pix_fmt", "rgb24", "-"]
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE)
    flagged, n = [], 0
    while True:
        buf = p.stdout.read(W * H * 3)
        if len(buf) < W * H * 3:
            break
        frame = n * step
        n += 1
        area, phase = state(frame)
        if phase != 0 or area < 3 or area > 22 or any(abs(frame - s) < 120 for s in switch):
            continue
        im = np.frombuffer(buf, np.uint8).reshape(H, W, 3)
        share = black_share(im[24:108])
        if share > limit and share > ff2.get(area, 0.0) + 0.10:
            flagged.append((frame, area, share))
    p.wait()
    runs = []
    for fr, a, s in flagged:
        if runs and runs[-1][1] == a and fr - runs[-1][0][1] <= 4 * step:
            runs[-1][0][1] = fr
            runs[-1][2] = max(runs[-1][2], s)
        else:
            runs.append([[fr, fr], a, s])
    for (f0, f1), a, s in runs:
        print(f"frames {f0}-{f1} ({f0 / 60:.0f}-{f1 / 60:.0f} s): area {a}, black up to {s:.0%} "
              f"(FF2's shots of the area: at most {ff2.get(a, 0.0):.0%})")
    print(f"{n} frames sampled every {step}, {len(flagged)} flagged in {len(runs)} runs")
    return 1 if flagged else 0


if __name__ == "__main__":
    sys.exit(main())
