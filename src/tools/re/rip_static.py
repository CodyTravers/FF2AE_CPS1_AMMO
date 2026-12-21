"""Rip every frame each character used in a recording, rendered from the ROM.

usage: python3 -I rip_static.py <ram capture dir> <out dir>

The capture (tools/capture/capture_ram.lua) has, per frame, low work RAM
(wram8k), OAM and regs.tsv, and every 60 frames full work RAM, VRAM and CGRAM.
For each active object slot (players $1000/$10B8, enemies $1170 + n*$B7) it reads
the graphics set (+$2C) and frame entry (+$36), looks up the graphics base in the
run-time table at $7E:A722, and renders the frame from the ROM
(tools/re/ff2_sprites.py). The sprite palette is the OAM palette of the pieces at
the object's screen position. Writes one sheet and one frames.json per graphics set:
entry address, size, feet anchor, pieces.
"""
import json
import os
import sys
from collections import Counter, defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "convert"))
from PIL import Image  # noqa: E402
from ff2_sprites import Rom, frame_pieces, render_frame  # noqa: E402
from snes_ppu import load_regs, oam_entries, palette  # noqa: E402

SLOTS = [0x1000, 0x10B8] + [0x1170 + i * 0xB7 for i in range(13)]


def main(cap, out):
    rom = Rom(os.path.join(HERE, "..", "..", "rom", "ff2.sfc"))
    regs = load_regs(os.path.join(cap, "regs.tsv"))
    os.makedirs(out, exist_ok=True)
    frames = sorted(regs)
    full = [f for f in frames if os.path.exists(os.path.join(cap, f"f{f:05d}.wram"))]
    seen = defaultdict(Counter)       # set -> entry -> count
    pal_votes = defaultdict(Counter)  # set -> OAM palette -> votes
    bases = {}
    for f in frames:
        w = open(os.path.join(cap, f"f{f:05d}.wram8k"), "rb").read()
        oam = oam_entries(open(os.path.join(cap, f"f{f:05d}.oam"), "rb").read(), int(regs[f]["oamMode"]))
        cam = int(regs[f]["bg0_hs"])
        wf_f = max([g for g in full if g <= f] or full[:1])
        wf = open(os.path.join(cap, f"f{wf_f:05d}.wram"), "rb").read()
        for s in SLOTS:
            if not (w[s] & 0x80):
                continue
            gset = w[s + 0x2C]
            entry = w[s + 0x36] | (w[s + 0x37] << 8) | (w[s + 0x38] << 16)
            if (entry >> 16) not in (0x83, 0x03) or (entry & 0xFFFF) < 0x8000:
                continue
            bases[gset] = wf[0xA722 + gset] | (wf[0xA723 + gset] << 8) | (wf[0xA724 + gset] << 16)
            seen[gset][entry] += 1
            sx = (w[s + 0x11] | (w[s + 0x12] << 8)) - cam
            sy = (w[s + 0x15] | (w[s + 0x16] << 8))
            for e in oam:
                if e["y"] < 224 and abs(e["x"] + e["w"] // 2 - sx) < 24 and sy - 100 < e["y"] < sy:
                    pal_votes[gset][e["pal"]] += 1
    cg_f = full[len(full) // 2]
    pal = palette(open(os.path.join(cap, f"f{cg_f:05d}.cgram"), "rb").read())
    summary = []
    for gset in sorted(seen):
        opal = pal_votes[gset].most_common(1)[0][0] if pal_votes[gset] else 0
        colours = [pal[128 + opal * 16 + i] for i in range(16)]
        base_off = Rom.off(bases[gset])
        recs, images = [], []
        for entry, count in sorted(seen[gset].items()):
            img, feet = render_frame(rom, entry, base_off, colours)
            if img is None:
                continue
            idx = len(recs)
            img.save(os.path.join(out, f"set{gset:02d}_{idx:03d}.png"))
            recs.append(dict(index=idx, entry=f"{entry:06x}", count=count, size=img.size, feet=feet,
                             pieces=[dict(x=x, y=y, size=sz, tile=t, word=wd)
                                     for x, y, sz, t, wd in frame_pieces(rom, entry)]))
            images.append(img)
        json.dump(dict(set=gset, base=f"{bases[gset]:06x}", oam_palette=opal, frames=recs),
                  open(os.path.join(out, f"set{gset:02d}.json"), "w"), indent=1)
        cell, cols = 104, 10
        rows = (len(images) + cols - 1) // cols
        sheet = Image.new("RGBA", (cols * cell, max(1, rows) * cell), (40, 40, 60, 255))
        for i, im in enumerate(images):
            im2 = im if im.height <= cell else im.resize((im.width * cell // im.height, cell))
            sheet.paste(im2, ((i % cols) * cell + (cell - im2.width) // 2, (i // cols) * cell + cell - im2.height), im2)
        sheet.save(os.path.join(out, f"set{gset:02d}_sheet.png"))
        summary.append(f"set {gset:2d}: base {bases[gset]:06x}, OAM palette {opal}, {len(recs)} frames")
    print("\n".join(summary))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
