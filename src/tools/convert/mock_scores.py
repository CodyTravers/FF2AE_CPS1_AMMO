"""Mock-ups of the arcade edition's score table (shown in the attract) and its initials entry
(after a game over or the ending when a score makes the table), in FF2's fonts and colours.

usage: python3 -I mock_scores.py <title capture dir> <title card dump prefix> <out dir> <captures dir> <player_pal.c>

  <title capture dir>   captures/title_ff2.sh output (out/ff2_title/logo): the steady title frame's
                        dump gives FF2's 8 x 8 ASCII font (BG3, chr $4000, palette 2) and the logo
  <title card dump>     a dump with a stage title card up (out/pres/boot1/video/f01236): FF2's
                        8 x 16 stage-name font
  <out dir>             out/m3s6_mockups
  <captures dir>        captures (sel_maki, sel_haggar, sel_carlos: the HUD portraits, BG3 $10-$13)
  <player_pal.c>        the sandbox's player_pal.c (build_palettes3.py: the colour sets)

Writes 384 x 224 pictures (CPS-1 pixels; text unwidened in 8-pixel cells, as the shell's text,
the logo widened the project's way) and scores_mockups.png, every option at 4:3:
  table_A / table_B / table_C   the attract's score table
  entry_A / entry_B / entry_C   the initials entry (three players entering at once)
  table_C_faces                 table C with each entry's HUD portrait, framed in its colour set
The names and scores are examples. Output stays outside git: it is made from the game's art.
"""
import os
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mock_title as mt  # noqa: E402
from snes_ppu import decode_tile, palette  # noqa: E402

TABLE = [("1ST", "0512300", "HAG", 1), ("2ND", "0388450", "MAK", 0), ("3RD", "0301200", "CRL", 2),
         ("4TH", "0254800", "AAA", 1), ("5TH", "0200000", "FF2", 0)]
NAMES = ("MAKI", "HAGGAR", "CARLOS")


def main():
    cap, card, out, faces_dir, pal_c = sys.argv[1:6]
    import re as _re
    nums = [int(x, 16) for x in _re.findall(r"0x([0-9a-f]{4})", open(pal_c).read().split("player_hair_pal")[0])]
    player_pal = [[nums[(c * 3 + v) * 16:(c * 3 + v) * 16 + 16] for v in range(3)] for c in range(3)]
    os.makedirs(out, exist_ok=True)
    (bg1, bg2, bg3), vram, cgram = mt.layers(cap, mt.STEADY)
    menu = mt.Font(vram, 0x4000, cgram, 2, False)
    cardv, cardc = open(card + ".vram", "rb").read(), open(card + ".cgram", "rb").read()
    tall = mt.Font(cardv, 0x4000, cardc, 1, True)
    logo = mt.widen(mt.over(mt.over(Image.new("RGBA", (256, 224), (0, 0, 0, 0)), bg2), bg1))
    bb = logo.getbbox()

    # FF2's colours: the title's fire and blue (BG1), the metal 2 (BG2), the menu text (BG3 palette 2)
    def lum(c):
        return 0.3 * c[0] + 0.59 * c[1] + 0.11 * c[2]
    pix1 = [c[:3] for c in mt.widen(bg1).getdata() if c[3]]
    fire = sorted({c for c in pix1 if c[0] > 150 and c[0] > c[2] + 60}, key=lambda c: -lum(c))
    fire_hi, fire_mid, fire_lo = fire[len(fire) // 6], fire[len(fire) // 2], fire[(5 * len(fire)) // 6]
    blue = min({c for c in pix1 if c[2] > 120 and c[2] > c[0] + 60}, key=lum)
    steel = sorted({c[:3] for c in mt.widen(bg2).getdata() if c[3]}, key=lum)
    st_dark, st_hi, st_top = steel[1], steel[(4 * len(steel)) // 5], steel[-1]
    fire_rows = {1: blue, 2: fire_lo, 3: fire_hi}
    fire_rows2 = {1: blue, 2: fire_lo, 3: fire_mid}
    steel_text = {1: st_dark, 2: st_dark, 3: st_top}
    # the players' colours as the HUD shows their names (P1 FF2's yellow, P2 blue, P3 green)
    pcol = [{1: (0, 0, 0), 2: (0x88, 0x55, 0), 3: (0xFF, 0xDD, 0x22)},
            {1: (0, 0, 0), 2: (0x22, 0x44, 0xAA), 3: (0x66, 0xBB, 0xFF)},
            {1: (0, 0, 0), 2: (0x22, 0x77, 0x22), 3: (0x77, 0xEE, 0x77)}]
    rank_col = [{1: (0, 0, 0), 2: fire_lo, 3: fire_hi}, {1: (0, 0, 0), 2: st_dark, 3: st_top}] + \
               [{k: menu.pal[k] for k in (1, 2, 3)}] * 3

    def black():
        return Image.new("RGBA", (384, 224), (0, 0, 0, 255))

    def centred(img, y, text, font=menu, **kw):
        font.draw(img, (384 - 8 * len(text)) // 2, y, text, **kw)

    def heading(img, y, text):
        centred(img, y, text, tall, row_colours=lambda r: fire_rows if r < 8 else fire_rows2)

    # ---- the score table ----
    def table_a():
        img = black()
        heading(img, 24, "BEST FIGHTERS")
        centred(img, 56, "RANK   SCORE   NAME", colours=steel_text)
        for i, (r, s, n, _) in enumerate(TABLE):
            line = f"{r}  {s}   {n}"
            centred(img, 80 + i * 20, line, colours=rank_col[i])
        centred(img, 200, "INSERT COIN")
        return img

    def table_b():
        img = black()
        small = logo.resize((logo.width // 2, logo.height // 2), Image.NEAREST)
        sb = small.getbbox()
        img.alpha_composite(small.crop(sb), ((384 - (sb[2] - sb[0])) // 2, 8))
        y0 = 8 + (sb[3] - sb[1]) + 10
        heading(img, y0, "HIGH SCORES")
        for i, (r, s, n, _) in enumerate(TABLE):
            centred(img, y0 + 26 + i * 14, f"{r} {s} {n}", colours=rank_col[i])
        centred(img, 208, "# CAPCOM CO.,LTD. 1993")
        return img

    def table_c():
        img = black()
        heading(img, 16, "TOP SCORES")
        dr = ImageDraw.Draw(img)
        for i, (r, s, n, ch) in enumerate(TABLE):
            y = 52 + i * 26
            dr.rectangle((40, y - 4, 343, y + 15), outline=mt.q4(st_dark) + (255,))
            menu.draw(img, 52, y + 2, r, colours=rank_col[i])
            tall.draw(img, 100, y - 1, s, row_colours=lambda rr: fire_rows if rr < 8 else fire_rows2)
            menu.draw(img, 172 + 8, y + 2, n, colours=pcol[ch])
            menu.draw(img, 228 + 8, y + 2, NAMES[ch], colours=steel_text)
        centred(img, 200, "INSERT COIN")
        return img

    # ---- the initials entry ----
    letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
    states = [("HA", "G", "0512300", "1ST"), ("M", "A", "0388450", "2ND"), ("", "C", "0301200", "3RD")]

    def entry_a():
        img = black()
        heading(img, 16, "ENTER YOUR INITIALS")
        for k, (done, cur, score, rank) in enumerate(states):
            x = 16 + k * 120
            menu.draw(img, x + 28, 56, f"PLAYER {k + 1}", colours=pcol[k])
            menu.draw(img, x + 28, 72, score, colours=steel_text)
            menu.draw(img, x + 44, 84, rank, colours=rank_col[k])
            name = (done + cur).ljust(3, ".")
            for j, ch in enumerate(name):
                cx = x + 36 + j * 16
                col = fire_rows if j == len(done) else {1: blue, 2: st_dark, 3: st_top}
                tall.draw(img, cx, 104, ch, row_colours=lambda r, c=col: c)
                if j == len(done):
                    ImageDraw.Draw(img).line((cx, 122, cx + 7, 122), fill=mt.q4(fire_hi) + (255,))
        centred(img, 152, "UP / DOWN  CHOOSE   ATTACK  ENTER")
        centred(img, 168, "JUMP  BACK")
        centred(img, 192, "TIME 27", colours=steel_text)
        return img

    def entry_b():
        img = black()
        heading(img, 8, "BEST FIGHTERS")
        for i, (r, s, n, _) in enumerate(TABLE[:5]):
            y = 40 + i * 16
            if i < 3:
                done, cur, _, _ = states[i]
                name = (done + cur).ljust(3, ".")
                menu.draw(img, 96, y, f"{r}  {s}", colours=pcol[i])
                menu.draw(img, 96 + 8 * 14, y, name, colours=pcol[i])
                menu.draw(img, 96 + 8 * 18, y, f"<P{i + 1}", colours=steel_text)
            else:
                menu.draw(img, 96, y, f"{r}  {s}  {n}", colours=rank_col[i])
        for j, ch in enumerate(letters):
            col = j % 14
            row = j // 14
            c = fire_rows if ch in "GAC" else {1: blue, 2: st_dark, 3: st_top}
            tall.draw(img, 80 + col * 16, 136 + row * 24, ch, row_colours=lambda r, cc=c: cc)
        centred(img, 196, "TIME 27", colours=steel_text)
        return img

    def entry_c():
        img = black()
        heading(img, 16, "NEW RECORD!")
        for k, (done, cur, score, rank) in enumerate(states):
            y = 56 + k * 40
            dr = ImageDraw.Draw(img)
            dr.rectangle((32, y - 6, 351, y + 25), outline=mt.q4(pcol[k][3]) + (255,))
            menu.draw(img, 44, y, f"{k + 1}P", colours=pcol[k])
            menu.draw(img, 44, y + 12, rank, colours=rank_col[k])
            tall.draw(img, 92, y + 2, score, row_colours=lambda r: fire_rows if r < 8 else fire_rows2)
            name = done + cur
            for j in range(3):
                ch = name[j] if j < len(name) else "-"
                col = fire_rows if j == len(done) else {1: blue, 2: st_dark, 3: st_top}
                tall.draw(img, 216 + j * 24, y + 2, ch, row_colours=lambda r, c=col: c)
            menu.draw(img, 300, y + 6, "END", colours=steel_text)
        centred(img, 192, "TIME 27", colours=steel_text)
        return img

    # ---- table C with the players' HUD portraits (the chosen design) ----
    faces = {}
    for c, n in enumerate(("carlos", "haggar", "maki")):              # the captures' names as build_assets.sh uses them (--char)
        v = open(os.path.join(faces_dir, f"sel_{n}", "video", "f01400.vram"), "rb").read()
        cg = open(os.path.join(faces_dir, f"sel_{n}", "video", "f01400.cgram"), "rb").read()
        pal = palette(cg)
        f = Image.new("RGBA", (16, 16), (0, 0, 0, 0))
        for (r, cc), t in {(0, 0): 0x11, (0, 1): 0x10, (1, 0): 0x13, (1, 1): 0x12}.items():
            px = decode_tile(v, (0x4000 * 2 + t * 16) & 0xFFFF, 2)
            for y in range(8):
                for x in range(8):
                    k = px[y][7 - x]                                   # the HUD's words are h-flipped
                    if k:
                        f.putpixel((cc * 8 + x, r * 8 + y), mt.q4(pal[12 + k]) + (255,))
        faces[c] = f
    set_col = {}                                                      # a colour set's main costume colour
    for c in range(3):
        for vset in range(3):
            words = player_pal[c][vset]
            cols = [((w >> 8 & 15) * 17, (w >> 4 & 15) * 17, (w & 15) * 17) for w in words[:15]]
            import colorsys
            sat = lambda q: colorsys.rgb_to_hsv(*[x / 255 for x in q])[1]
            best = max(cols[4:14], key=lambda q: sat(q) * (sum(q) + 1))
            if c == 2 and vset == 2:                                  # Carlos's third set: white (build_palettes3.THIRD)
                best = max(cols[8:14], key=sum)
            set_col[c, vset] = best
    ROWS = [("1ST", "0512300", "HAG", 1, 0), ("2ND", "0388450", "MAK", 0, 1), ("3RD", "0301200", "CRL", 2, 2),
            ("4TH", "0254800", "AAA", 0, 0), ("5TH", "0200000", "RYU", 1, 2)]

    def table_c_faces():
        img = black()
        heading(img, 16, "TOP SCORES")
        dr = ImageDraw.Draw(img)
        for i, (r, s_, n, ch, vs) in enumerate(ROWS):
            y = 48 + i * 30
            col = mt.q4(set_col[ch, vs]) + (255,)
            dr.rectangle((32, y - 6, 351, y + 19), outline=col)
            menu.draw(img, 44, y + 2, r, colours=rank_col[i])                     # rank, score, initials, name, face
            tall.draw(img, 92, y - 1, s_, row_colours=lambda rr: fire_rows if rr < 8 else fire_rows2)
            menu.draw(img, 180, y + 2, n, colours={1: (0, 0, 0), 2: tuple(x // 2 for x in set_col[ch, vs]), 3: set_col[ch, vs]})
            menu.draw(img, 232, y + 2, NAMES[ch], colours=steel_text)
            img.alpha_composite(faces[ch], (308, y - 2))
            dr.rectangle((306, y - 4, 325, y + 15), outline=col)
        centred(img, 204, "INSERT COIN")
        return img

    img = table_c_faces()
    img.convert("RGB").save(os.path.join(out, "table_C_faces.png"))
    big = mt.at43(img)
    big.save(os.path.join(out, "table_C_faces_4x3.png"))

    # ---- colour schemes for table C and entry A: filled letters (the ASCII font's pen 1 is the
    # letter, pen 3 its shadow edge; FF2's menu draws pen 1 cream, pen 3 navy) ----
    cream, navy = menu.pal[1], menu.pal[3]
    white = tall.pal[3]
    medal = [fire_hi, st_top, fire_mid]

    def filled(fill, edge=None):
        e = edge or navy
        return {1: fill, 2: e, 3: e}

    def grad(edge=None):
        rows = [white, white, white, (0xFF, 0xEE, 0x99), (0xFF, 0xDD, 0x55), fire_hi, fire_hi, fire_mid]
        return {"row_colours": lambda gy: filled(rows[gy], edge or blue)}

    def as_kw(c):
        return c if isinstance(c, dict) and "row_colours" in c else {"colours": c}

    SCHEMES = [
        ("a  cream, navy edge (FF2's menu and clear text)",
         dict(rank=lambda i: filled(cream), init=lambda ch, vs: filled(cream), name=filled(cream),
              label=lambda k: filled(cream), small=filled(cream), help=filled(cream))),
        ("b  each row in its colour set's colour",
         dict(rank=lambda i: filled(set_col[ROWS[i][3], ROWS[i][4]]), init=lambda ch, vs: filled(set_col[ch, vs]),
              name=None, label=lambda k: filled(player_col[k]), small=filled(cream), help=filled(cream))),
        ("c  white to gold, as the title's text",
         dict(rank=lambda i: grad(), init=lambda ch, vs: grad(), name=grad(), label=lambda k: grad(),
              small=grad(), help=filled(cream))),
        ("d  medals for the ranks, the set's colour for the initials, cream names",
         dict(rank=lambda i: filled(medal[i]) if i < 3 else filled(cream), init=lambda ch, vs: filled(set_col[ch, vs]),
              name=filled(cream), label=lambda k: filled(player_col[k]), small=filled(white), help=filled(cream))),
    ]
    player_col = [(0xFF, 0xDD, 0x22), (0x66, 0xBB, 0xFF), (0x77, 0xEE, 0x77)]

    def table_scheme(sc):
        img = black()
        heading(img, 16, "TOP SCORES")
        dr = ImageDraw.Draw(img)
        for i, (r, s_, n, ch, vs) in enumerate(ROWS):
            y = 48 + i * 30
            col = mt.q4(set_col[ch, vs]) + (255,)
            dr.rectangle((32, y - 6, 351, y + 19), outline=col)
            menu.draw(img, 44, y + 2, r, **as_kw(sc["rank"](i)))
            tall.draw(img, 92, y - 1, s_, row_colours=lambda rr: fire_rows if rr < 8 else fire_rows2)
            menu.draw(img, 180, y + 2, n, **as_kw(sc["init"](ch, vs)))
            menu.draw(img, 232, y + 2, NAMES[ch], **as_kw(sc["name"] or filled(set_col[ch, vs])))
            img.alpha_composite(faces[ch], (308, y - 2))
            dr.rectangle((306, y - 4, 325, y + 15), outline=col)
        centred(img, 204, "INSERT COIN", **as_kw(sc["help"]))
        return img

    def entry_scheme(sc):
        img = black()
        heading(img, 16, "ENTER YOUR INITIALS")
        for k, (done, cur, score, rank) in enumerate(states):
            x = 16 + k * 120
            menu.draw(img, x + 28, 56, f"PLAYER {k + 1}", **as_kw(sc["label"](k)))
            menu.draw(img, x + 28, 72, score, **as_kw(sc["small"]))
            menu.draw(img, x + 44, 84, rank, **as_kw(sc["rank"](k)))
            name = (done + cur).ljust(3, ".")
            for j, ch in enumerate(name):
                cx = x + 36 + j * 16
                col = fire_rows if j == len(done) else {1: blue, 2: st_dark, 3: st_top}
                tall.draw(img, cx, 104, ch, row_colours=lambda r, c=col: c)
                if j == len(done):
                    ImageDraw.Draw(img).line((cx, 122, cx + 7, 122), fill=mt.q4(fire_hi) + (255,))
        centred(img, 152, "UP / DOWN  CHOOSE   ATTACK  ENTER", **as_kw(sc["help"]))
        centred(img, 168, "JUMP  BACK", **as_kw(sc["help"]))
        centred(img, 192, "TIME 27", **as_kw(sc["small"]))
        return img

    sheet = Image.new("RGB", (2 * (mt.W43 + 8), len(SCHEMES) * (mt.H43 + 22)), (24, 24, 24))
    d = ImageDraw.Draw(sheet)
    for i, (label, sc) in enumerate(SCHEMES):
        for j, fn in enumerate((table_scheme, entry_scheme)):
            img = fn(sc)
            img.convert("RGB").save(os.path.join(out, f"scheme_{label[0]}_{'table' if j == 0 else 'entry'}.png"))
            x, y = j * (mt.W43 + 8), i * (mt.H43 + 22)
            sheet.paste(mt.at43(img), (x, y + 22))
            d.text((x + 4, y + 5), f"{label}  ({'table C' if j == 0 else 'entry A'})", fill=(255, 255, 255))
    sheet.save(os.path.join(out, "scores_schemes.png"))

    pics = [("table_A", "A  table: black, FF2's stage-name heading, rows by rank", table_a),
            ("table_B", "B  table: the logo above, compact rows, the copyright", table_b),
            ("table_C", "C  table: framed rows, the score in the tall font, the character", table_c),
            ("entry_A", "A  entry: three columns, each player's three letters", entry_a),
            ("entry_B", "B  entry: in the table, a letter grid below (arcade style)", entry_b),
            ("entry_C", "C  entry: a framed row per player, END to finish", entry_c)]
    sheet = Image.new("RGB", (3 * (mt.W43 + 8), 2 * (mt.H43 + 22)), (24, 24, 24))
    d = ImageDraw.Draw(sheet)
    for i, (name, label, fn) in enumerate(pics):
        img = fn()
        img.convert("RGB").save(os.path.join(out, name + ".png"))
        x, y = (i % 3) * (mt.W43 + 8), (i // 3) * (mt.H43 + 22)
        sheet.paste(mt.at43(img), (x, y + 22))
        d.text((x + 4, y + 5), label, fill=(255, 255, 255))
    sheet.save(os.path.join(out, "scores_mockups.png"))
    print("logo box", bb, "written", out)


if __name__ == "__main__":
    main()
