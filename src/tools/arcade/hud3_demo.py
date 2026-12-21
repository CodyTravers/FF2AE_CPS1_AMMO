"""Pictures of the 3-player HUD as the CPS-1 shows it: runs hud3_demo (the
HUD code and the cell lookup the platform uses) and draws its cells with the
converted tiles and palettes from the assets folder.
usage: python3 -I hud3_demo.py <ff2 rom> <assets dir> <backdrop 384x224 png> <out png>"""
import os
import subprocess
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
from cps1_render import c_words, put, sc1_tile, tile16  # noqa: E402


def main():
    rom, assets, backdrop, out = sys.argv[1:5]
    tool = os.path.join(ROOT, "out", "arcade", "hud3_demo")
    os.makedirs(os.path.dirname(tool), exist_ok=True)
    subprocess.run(["gcc", "-std=c99", "-O2", "-I", assets, "-o", tool, os.path.join(HERE, "hud3_demo.c"),
                    os.path.join(ROOT, "game", "engine", "hud.c"), os.path.join(ROOT, "game", "arcade", "hud3_draw.c"),
                    os.path.join(assets, "hud3_assets.c")], check=True)
    res = subprocess.run([tool, rom, os.path.join(assets, "hud_template.txt")], check=True,
                         capture_output=True, text=True).stdout.split("\n")
    gfx = open(os.path.join(assets, "gfx.bin"), "rb").read()
    sc1 = c_words(os.path.join(assets, "hud_assets.c"), "palette_sc1")
    h3 = c_words(os.path.join(assets, "hud3_assets.c"), "hud3_pal")
    hh = open(os.path.join(assets, "hud3_assets.h")).read()
    import re
    own3 = int(re.search(r"HUD3_PAL_OWN3 (\d+)", hh).group(1))
    sc1 = sc1 + [0] * (1024 - len(sc1))
    sc1[own3 * 16:own3 * 16 + 32] = h3
    obj = c_words(os.path.join(assets, "hud_assets.c"), "hud_obj_pal")
    back = Image.open(backdrop).convert("RGB")
    band = back.crop((0, 48, 384, 96))                 # street behind the HUD rows
    scenes = []
    for line in res:
        f = line.split()
        if not f:
            continue
        if f[0] == "scene":
            img = back.copy()
            img.paste((0, 0, 0), (0, 0, 384, 16))
            img.paste(band, (0, 16))
            scenes.append((f[1], img))
        elif f[0] == "cell":
            r, c, code, pal = map(int, f[1:])
            put(scenes[-1][1], c * 8, 16 + r * 8, sc1_tile(gfx, code, (c + 8) & 1), sc1[pal * 16:pal * 16 + 16])
        elif f[0] == "spr":
            x, y, code, pal = map(int, f[1:])
            put(scenes[-1][1], x, y, tile16(gfx, code), obj[(pal - 30) * 16:(pal - 30) * 16 + 16])
    titles = {"three": "three players in play, object panels under players 1 and 3",
              "players": "friendly fire: each object panel names the player hit (Maki, Carlos, Haggar)",
              "join": "player 3 picking (cursor on Maki, 7 s), player 2's continue countdown",
              "messages": "player 1 GAME OVER, player 2 INSERT COIN, player 3 Carlos in play",
              "free": "free play: PUSH START"}
    S = 2
    sheet = Image.new("RGB", (384 * S, len(scenes) * (56 * S + 14) + 4), (24, 24, 24))
    d = ImageDraw.Draw(sheet)
    for i, (name, img) in enumerate(scenes):
        y = i * (56 * S + 14)
        d.text((4, y + 1), titles.get(name, name), fill=(230, 230, 230))
        sheet.paste(img.crop((0, 4, 384, 60)).resize((384 * S, 56 * S), Image.NEAREST), (0, y + 13))
    sheet.save(out)
    full = scenes[0][1].resize((384 * 2, 224 * 2), Image.NEAREST)
    full.save(out.replace(".png", "_frame.png"))
    print(f"{len(scenes)} scenes -> {out}")


if __name__ == "__main__":
    main()
