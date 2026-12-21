"""A contact sheet of a sandbox run's named snapshots, at 4:3.

usage: python3 -I contact_sheet.py <run dir> <out png> [<snapshot numbers, comma separated>] [columns]

<run dir> is a tools/mame/run_sandbox.sh / video_sandbox.sh scratch dir: its sandbox_log.tsv names
the snapshots ("# shell ... snap <n> <name>", SANDBOX_PLAY=shell) and snap/<set>/<n>.png holds
them (384 x 224, shown at 4:3 as a CPS-1 monitor does).
"""
import glob
import os
import re
import sys

from PIL import Image, ImageDraw

W, H, LAB = 448, 336, 16


def main():
    d, out = sys.argv[1:3]
    names = {}
    for line in open(os.path.join(d, "sandbox_log.tsv")):
        m = re.match(r"# shell .*\(boot frame (\d+).*: snap (\d+) (.*)", line)
        if m:
            names[int(m.group(2))] = (int(m.group(1)), m.group(3))
    ids = [int(x) for x in sys.argv[3].split(",")] if len(sys.argv) > 3 and sys.argv[3] else sorted(names)
    cols = int(sys.argv[4]) if len(sys.argv) > 4 else 4
    rows = (len(ids) + cols - 1) // cols
    img = Image.new("RGB", (cols * W, rows * (H + LAB)), (20, 20, 20))
    dr = ImageDraw.Draw(img)
    for i, n in enumerate(ids):
        p = os.path.join(next(iter(glob.glob(os.path.join(d, "snap", "*", ""))), d), "%04d.png" % n)
        if not os.path.exists(p):
            continue
        x, y = (i % cols) * W, (i // cols) * (H + LAB)
        img.paste(Image.open(p).convert("RGB").resize((W, H), Image.LANCZOS), (x, y + LAB))
        boot, name = names.get(n, (0, ""))
        dr.text((x + 3, y + 2), f"{n} (boot {boot}): {name}"[:74], fill=(255, 255, 0))
    img.save(out)
    print(f"{out}: {len(ids)} stills")


if __name__ == "__main__":
    main()
