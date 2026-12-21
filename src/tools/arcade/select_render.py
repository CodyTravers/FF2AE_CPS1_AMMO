"""Pictures of the character select screen as the CPS-1 shows it: runs
select_render (the select logic and drawing the platform calls) and draws
what it outputs with the converted tiles and palettes.
usage: python3 -I select_render.py <ff2 rom> <assets dir> <out png>"""
import os
import subprocess
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
from cps1_render import c_words, put, sc1_tile, tile16  # noqa: E402


def main():
    rom, assets, out = sys.argv[1:4]
    tool = os.path.join(ROOT, "out", "arcade", "select_render")
    os.makedirs(os.path.dirname(tool), exist_ok=True)
    g = os.path.join(ROOT, "game")
    subprocess.run(["gcc", "-std=c99", "-O2", "-Wall", "-I", assets, "-o", tool, os.path.join(HERE, "select_render.c"),
                    os.path.join(g, "arcade", "select.c"), os.path.join(g, "arcade", "select_draw.c"),
                    os.path.join(g, "arcade", "hud3_draw.c"), os.path.join(g, "engine", "hud.c"),
                    os.path.join(assets, "hud3_assets.c"), os.path.join(assets, "select_assets.c")], check=True)
    lines = subprocess.run([tool, rom], check=True, capture_output=True, text=True).stdout.split("\n")
    gfx = open(os.path.join(assets, "gfx.bin"), "rb").read()
    sc2p = c_words(os.path.join(assets, "select_assets.c"), "select_sc2_pal")
    objp = c_words(os.path.join(assets, "select_assets.c"), "select_obj_pal")
    sc1p = c_words(os.path.join(assets, "hud_assets.c"), "palette_sc1")
    scenes = []
    for line in lines:
        f = line.split()
        if not f:
            continue
        if f[0] == "scene":
            scenes.append([f[1], Image.new("RGB", (384, 224), (0, 0, 0)), [], []])
        elif f[0] == "sc2":
            bx, by, code, pal = map(int, f[1:])
            put(scenes[-1][1], bx * 16, by * 16, tile16(gfx, code), sc2p[pal * 16:pal * 16 + 16])
        elif f[0] == "sc1":
            scenes[-1][2].append(tuple(map(int, f[1:])))
        elif f[0] == "spr":
            scenes[-1][3].append(tuple(map(int, f[1:])))
    for name, img, cells, sprs in scenes:
        for col, row, code, pal in cells:
            put(img, col * 8, row * 8, sc1_tile(gfx, code, (col + 8) & 1), sc1p[pal * 16:pal * 16 + 16])
        for x, y, code, pal in reversed(sprs):              # earlier sprites in front
            put(img, x, y, tile16(gfx, code), objp)
    titles = {"start": "three players join: each cursor on its own portrait (moving cursors flash)",
              "moved": "player 2 took Maki; player 3 moved onto player 1's Haggar (their labels take turns)",
              "moved_p1": "the same, half a second later"}
    W, H = 384 * 2, 224 * 2
    sheet = Image.new("RGB", (W, len(scenes) * (H + 16)), (24, 24, 24))
    d = ImageDraw.Draw(sheet)
    for i, (name, img, _, _) in enumerate(scenes):
        d.text((4, i * (H + 16) + 2), titles.get(name, name), fill=(230, 230, 230))
        sheet.paste(img.resize((W, H), Image.NEAREST), (0, i * (H + 16) + 16))
    sheet.save(out)
    scenes[0][1].resize((W, H), Image.NEAREST).save(out.replace(".png", "_start.png"))
    print(f"{len(scenes)} scenes -> {out}")


if __name__ == "__main__":
    main()
