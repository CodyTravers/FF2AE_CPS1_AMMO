"""FF2's story against the build's, still by still, at 4:3.

usage: python3 -I intro_compare.py <run dir> <out png> <FF2 capture dir>...

<run dir>  a SANDBOX_PLAY=attract run (tools/mame/video_sandbox.sh): its sandbox_log.tsv names
           the snapshots ("# shell ... snap <n> FF2 frame <f>: <name>") and snap/<set>/<n>.png
           holds them (a fresh directory: MAME numbers snapshots after the ones already there)
<FF2 capture dir>  captures/intro_ff2.sh runs with a screenshot every frame (out/ff2_intro/full,
           out/ff2_intro/full2): shots/fNNNNNN.png

Each row: FF2's frame f (256 x 224) and the build's still of the same FF2 frame (384 x 224), both
shown at 4:3; the snapshots that name no FF2 frame (the title, the demo) follow on their own.
"""
import glob
import os
import re
import sys

from PIL import Image, ImageDraw

W, H, LAB = 448, 336, 18


def main():
    d, out = sys.argv[1:3]
    caps = sys.argv[3:]
    snaps = []
    for line in open(os.path.join(d, "sandbox_log.tsv")):
        m = re.match(r"# shell .*: snap (\d+) (.*)", line)
        if m:
            f = re.match(r"FF2 frame (\d+): (.*)", m.group(2))
            snaps.append((int(m.group(1)), int(f.group(1)) if f else None, f.group(2) if f else m.group(2)))

    def shot(f):
        for c in caps:
            p = os.path.join(c, "shots", f"f{f:06d}.png")
            if os.path.exists(p):
                return Image.open(p).convert("RGB")
        return None
    pairs = [s for s in snaps if s[1] is not None]
    rest = [s for s in snaps if s[1] is None]
    cols = 2
    rows = (len(pairs) + cols - 1) // cols + (len(rest) + 2 * cols - 1) // (2 * cols)
    img = Image.new("RGB", (cols * (2 * W + 12), rows * (H + LAB)), (20, 20, 20))
    dr = ImageDraw.Draw(img)
    for i, (n, f, name) in enumerate(pairs):
        x, y = (i % cols) * (2 * W + 12), (i // cols) * (H + LAB)
        s = shot(f)
        if s:
            img.paste(s.resize((W, H), Image.LANCZOS), (x, y + LAB))
        b = Image.open(os.path.join(glob.glob(os.path.join(d, "snap", "*", ""))[0], f"{n:04d}.png")).convert("RGB")
        img.paste(b.resize((W, H), Image.LANCZOS), (x + W + 4, y + LAB))
        dr.text((x + 4, y + 3), f"FF2 frame {f} (left: FF2, right: CPS-1 build): {name}", fill=(255, 255, 255))
    y0 = ((len(pairs) + cols - 1) // cols) * (H + LAB)
    for i, (n, _, name) in enumerate(rest):
        x, y = (i % (2 * cols)) * (W + 6), y0 + (i // (2 * cols)) * (H + LAB)
        b = Image.open(os.path.join(glob.glob(os.path.join(d, "snap", "*", ""))[0], f"{n:04d}.png")).convert("RGB")
        img.paste(b.resize((W, H), Image.LANCZOS), (x, y + LAB))
        dr.text((x + 4, y + 3), f"build: {name}", fill=(255, 255, 255))
    img.save(out)
    print(f"{out}: {len(pairs)} pairs, {len(rest)} more stills")


if __name__ == "__main__":
    main()
