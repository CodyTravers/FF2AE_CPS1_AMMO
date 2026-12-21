"""Stitch FF2 background layers from a Mesen2 capture into long strips.

usage: python3 -I stitch_bg.py <capture dir> <out dir>

The recording is split into scenes wherever BG1's scroll jumps by more than
40 px between dumps (FF2 resets the scroll when it loads a new area). Within a
scene, for BG1 and BG2 (layers 0 and 1), each frame whose scroll moved 8+ pixels
since the last one used is rendered and its visible 256x224 window pasted at
world x = hscroll. Writes bg<L>_strip.png (first scene) or
bg<L>_strip_s<N>.png (scene N >= 1), RGBA with colour 0 transparent, and
matching bg<L>_prio*.png (L: 0 empty, 128 low priority, 255 high priority).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from PIL import Image  # noqa: E402
from snes_ppu import load_regs, layer_params, render_bg, window  # noqa: E402


def scenes(regs):
    frames = sorted(regs)
    out, cur, last = [], [], None
    for f in frames:
        hs = int(regs[f]["bg0_hs"])
        if last is not None and abs(hs - last) > 40:
            out.append(cur)
            cur = []
        cur.append(f)
        last = hs
    out.append(cur)
    return out


def stitch(cap, out_dir, layer, frames, suffix="", bpp=4):
    regs = load_regs(os.path.join(cap, "regs.tsv"))
    picks, last = [], None
    for f in frames:
        hs = int(regs[f][f"bg{layer}_hs"])
        if last is None or abs(hs - last) >= 8:
            picks.append(f)
            last = hs
    picks.append(frames[-1])
    hs_all = [int(regs[f][f"bg{layer}_hs"]) for f in picks]
    x0, x1 = min(hs_all), max(hs_all) + 256
    strip = Image.new("RGBA", (x1 - x0, 224), (0, 0, 0, 0))
    prio = Image.new("L", (x1 - x0, 224), 0)
    for f in picks:
        r = regs[f]
        p = layer_params(r, layer)
        vram = open(os.path.join(cap, f"f{f:05d}.vram"), "rb").read()
        cg = open(os.path.join(cap, f"f{f:05d}.cgram"), "rb").read()
        full, pri = render_bg(vram, cg, p["map_word"], p["chr_word"], bpp, p["double_w"], p["double_h"])
        strip.paste(window(full, p["hs"], p["vs"]), (p["hs"] - x0, 0))
        prio.paste(window(pri, p["hs"], p["vs"]), (p["hs"] - x0, 0))
    strip.save(os.path.join(out_dir, f"bg{layer}_strip{suffix}.png"))
    prio.save(os.path.join(out_dir, f"bg{layer}_prio{suffix}.png"))
    return len(picks), x0, x1


if __name__ == "__main__":
    cap, out_dir = sys.argv[1], sys.argv[2]
    os.makedirs(out_dir, exist_ok=True)
    regs = load_regs(os.path.join(cap, "regs.tsv"))
    for i, frames in enumerate(scenes(regs)):
        suffix = "" if i == 0 else f"_s{i}"
        for layer in (0, 1):
            n, x0, x1 = stitch(cap, out_dir, layer, frames, suffix)
            print(f"scene {i} (frames {frames[0]}-{frames[-1]}) bg{layer}: {n} frames, "
                  f"world x {x0}..{x1} ({x1 - x0} px)")
