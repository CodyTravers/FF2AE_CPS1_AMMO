"""Rip one character's animation frames from a Mesen2 capture via OAM.

usage: python3 -I rip_sprites.py <capture dir> <out dir> <obj palette 0-7>

Every dump: draw the OAM entries using the given sprite palette onto a
transparent 256x256 canvas, crop to their bounding box and keep frames with
new pixels. Anchor = bottom-centre of the bounding box (feet), a stand-in
until the game's own object position is found in RAM.
Writes frame_NNN.png, a contact sheet and frames.json (piece layout per frame).
"""
import hashlib
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from PIL import Image  # noqa: E402
from snes_ppu import draw_sprite, load_regs, oam_entries  # noqa: E402


def main(cap, out_dir, pal):
    os.makedirs(out_dir, exist_ok=True)
    regs = load_regs(os.path.join(cap, "regs.tsv"))
    seen, frames = {}, []
    for f in sorted(regs):
        r = regs[f]
        oam = open(os.path.join(cap, f"f{f:05d}.oam"), "rb").read()
        ents = [e for e in oam_entries(oam, int(r["oamMode"]))
                if e["pal"] == pal and e["y"] < 224 and -64 < e["x"] < 256]
        if not ents:
            continue
        vram = open(os.path.join(cap, f"f{f:05d}.vram"), "rb").read()
        cg = open(os.path.join(cap, f"f{f:05d}.cgram"), "rb").read()
        img = Image.new("RGBA", (256, 256), (0, 0, 0, 0))
        for e in reversed(ents):  # lower OAM index drawn last = on top
            draw_sprite(img, e, vram, cg, int(r["oamBase"]), int(r["oamOffset"]))
        box = img.getbbox()
        if not box:
            continue
        crop = img.crop(box)
        key = hashlib.sha1(crop.tobytes() + bytes(crop.size)).hexdigest()
        if key in seen:
            seen[key]["count"] += 1
            continue
        idx = len(frames)
        crop.save(os.path.join(out_dir, f"frame_{idx:03d}.png"))
        ax, ay = (box[0] + box[2]) // 2, box[3]
        rec = dict(index=idx, first_capture_frame=f, count=1, size=crop.size,
                   anchor=[ax - box[0], ay - box[1]],
                   pieces=[dict(dx=e["x"] - ax, dy=e["y"] - ay, w=e["w"], h=e["h"],
                                tile=e["tile"], hf=e["hf"], vf=e["vf"]) for e in ents])
        seen[key] = rec
        frames.append(rec)
    json.dump(frames, open(os.path.join(out_dir, "frames.json"), "w"), indent=1)
    # contact sheet
    cell = 80
    cols = 12
    rows = (len(frames) + cols - 1) // cols
    sheet = Image.new("RGBA", (cols * cell, rows * cell), (40, 40, 60, 255))
    for i, rec in enumerate(frames):
        im = Image.open(os.path.join(out_dir, f"frame_{i:03d}.png"))
        x = (i % cols) * cell + (cell - im.width) // 2
        y = (i // cols) * cell + (cell - im.height)
        sheet.paste(im, (x, y), im)
    sheet.save(os.path.join(out_dir, "sheet.png"))
    print(f"{len(frames)} unique frames from {sum(r['count'] for r in frames)} sightings")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2], int(sys.argv[3]))
