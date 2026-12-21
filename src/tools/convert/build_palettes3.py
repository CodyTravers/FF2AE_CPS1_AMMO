"""The players' sprite palettes for three players, from your FF2 ROM.

usage: python3 -I build_palettes3.py <ff2 rom> <assets dir>

FF2 gives each character a palette id ($82:E814[character]: Maki $00, Haggar
$01, Carlos $02) and, for player 2 when both players are on one character
($ADCD set, $82:9FAC), the id three entries on ($43, $44, $45); the colours
are at $83:F560 + id x 32. Two or three players may pick the same character
here (game/arcade/select.h: variants in the order they picked), so each
character gets three palettes:
  variant 0: FF2's own;
  variant 1: FF2's second-player colours;
  variant 2: variant 0 with the costume recoloured, one look per character
    (THIRD) so three players on one character, and three players on three
    characters in their third sets, are told apart: Maki emerald green,
    Haggar plum purple, Carlos white. The costume pens are the ones FF2's
    second-player palette recolours (hue moved more than 30 degrees, or
    saturation by more than 0.15; the skin pens FF2 only nudges stay as
    variant 0's). A hue look turns them so their mean hue (weighted by
    saturation) is the look's hue, keeping each pen's offset from the mean,
    its saturation (a grey pen FF2 tints takes FF2's tint saturation) and
    its lightness; the white look takes saturation 0.07 and lightness
    0.25 + 0.85 x the pen's. The tool checks each hue look is at least 60
    degrees from that character's FF2 costume hues and from the other hue
    looks, and lists the nearest stage 1 enemy palette hue for each.

Hair: Maki's hair and dress share FF2 colours 6-11 (pens 5-10), so FF2's
second-player set recolours both. build_sandbox_assets.py gives her hair
pieces of their own (frame_hair); HAIR[character][variant] picks the hair's
colours per set: "red" (FF2's set 0 colours 6-11, Maki's red hair) or "own"
(the set's own, as FF2 draws it).

Writes <assets dir>/player_pal.h / player_pal.c: player_pal[character]
[variant][16] CPS-1 sprite palette words (pen n = FF2 colour n + 1, pen 15
transparent, as build_sandbox_assets.py maps sprite colours), and
player_hair_pal[character][variant][16], the palette for the hair pieces:
player_pal's with the hair pens from HAIR (equal to player_pal where the
hair is "own" and for the characters without hair pieces).
"""
import colorsys
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools", "re"))
from cps1_gfx import cps_colour_dark  # noqa: E402
from snes_ppu import palette  # noqa: E402

PAL_TABLE = 0x83F560
NAMES = ("Maki", "Haggar", "Carlos")      # FF2 character numbers 0-2


def lorom(addr):
    return ((addr >> 16) & 0x7F) * 0x8000 + (addr & 0xFFFF) - 0x8000


def rom_palette(rom, L):
    o = lorom(PAL_TABLE + L * 32)
    return palette(rom[o:o + 32] + bytes(480))[1:16]


def hsv(c):
    return colorsys.rgb_to_hsv(*(x / 255 for x in c))


def hue_dist(a, b):
    d = abs(a - b) % 1.0
    return min(d, 1 - d)


def costume(p0, p1):
    out = []
    for i in range(15):
        h0, s0, _ = hsv(p0[i])
        h1, s1, _ = hsv(p1[i])
        if p0[i] != p1[i] and ((s0 > 0.1 and s1 > 0.1 and hue_dist(h0, h1) > 30 / 360) or abs(s0 - s1) > 0.15):
            out.append(i)
    return out


def mean_hue(p, pens):
    import math
    x = y = 0.0
    for i in pens:
        h, s, _ = hsv(p[i])
        x += s * math.cos(2 * math.pi * h)
        y += s * math.sin(2 * math.pi * h)
    return (math.atan2(y, x) / (2 * math.pi)) % 1.0


# the third set's look per FF2 character: ("hue", degrees) or ("white",)
THIRD = {0: ("hue", 135), 1: ("hue", 315), 2: ("white",)}
# the hair's colours per character and variant: "red" = FF2 set 0's colours
# 6-11, "own" = the variant's (characters without hair pieces: all "own")
HAIR = {0: ("red", "red", "red")}
HAIR_COLOURS = range(6, 12)               # FF2 colours of Maki's hair and dress ramp (pens 5-10)


def hair_palette(pals, c, v):
    """the colours (FF2 1-15) for character c's hair pieces in variant v"""
    out = list(pals[c][v])
    if HAIR.get(c, ("own",) * 3)[v] == "red":
        for n in HAIR_COLOURS:
            out[n - 1] = pals[c][0][n - 1]
    return out


# stage 1's enemy palette ids (build_sandbox_assets.py's report: the ids drawn
# other than the players' $00, $01 and the flashes $24, $25)
STAGE1_ENEMY_IDS = (0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x0A, 0x0B, 0x0C, 0x0F, 0x10, 0x16, 0x17, 0x18,
                    0x1E, 0x20, 0x30, 0x32, 0x38, 0x41, 0x42)


def third(p0, p1, look):
    pens = costume(p0, p1)
    m0 = mean_hue(p0, pens)
    out = list(p0)
    for i in pens:
        h0, s0, v0 = hsv(p0[i])
        _, s1, _ = hsv(p1[i])
        if look[0] == "hue":
            h, sat, val = (h0 - m0 + look[1] / 360) % 1, (s0 if s0 > 0.1 else s1), v0
        else:
            h, sat, val = h0, 0.07, min(1.0, 0.25 + 0.85 * v0)
        r, g, b = colorsys.hsv_to_rgb(h, sat, val)
        out[i] = (round(r * 255), round(g * 255), round(b * 255))
    return out, pens, m0


def check_looks(rom, costume_hues):
    """each hue look against its character's FF2 costume hues, the other hue
    looks and stage 1's enemy palettes (their pens of saturation over 0.35)"""
    enemy = []
    for L in STAGE1_ENEMY_IDS:
        for col in rom_palette(rom, L):
            h, sat, val = hsv(col)
            if sat > 0.35 and val > 0.25 and not 0.0 < h * 360 < 50:     # skin and leather tones left out
                enemy.append((h, L))
    for c, look in THIRD.items():
        if look[0] != "hue":
            print(f"  {NAMES[c]} third set: white (no hue)")
            continue
        h = look[1] / 360
        own = min(hue_dist(h, x) for x in costume_hues[c]) * 360
        others = [hue_dist(h, l[1] / 360) * 360 for k, l in THIRD.items() if k != c and l[0] == "hue"]
        near = min(enemy, key=lambda e: hue_dist(h, e[0]))
        print(f"  {NAMES[c]} third set: hue {look[1]}; {own:.0f} degrees from its FF2 sets, "
              f"{min(others) if others else 360:.0f} from the other looks; nearest enemy hue "
              f"{near[0] * 360:.0f} (palette ${near[1]:02X})")
        if own < 60 or (others and min(others) < 60):
            raise SystemExit(f"{NAMES[c]}'s third set is too close to another set")


def main():
    rom_path, out = sys.argv[1:3]
    rom = open(rom_path, "rb").read()
    ids = [rom[lorom(0x82E814 + c)] for c in range(6)]
    pals, hues = [], {}
    for c in range(3):
        p0, p1 = rom_palette(rom, ids[c]), rom_palette(rom, ids[c + 3])
        p2, pens, m0 = third(p0, p1, THIRD[c])
        pals.append((p0, p1, p2))
        hues[c] = (m0, mean_hue(p1, pens))
        print(f"{NAMES[c]}: ids ${ids[c]:02X} / ${ids[c + 3]:02X}; costume pens {[k + 1 for k in pens]}, "
              f"costume hue {m0 * 360:.0f} / {hues[c][1] * 360:.0f}; third set {THIRD[c]}")
    check_looks(rom, hues)
    hairs = [[hair_palette(pals, c, v) for v in range(3)] for c in range(3)]
    for c, row in HAIR.items():
        print(f"  {NAMES[c]} hair per set: {', '.join(row)}")
    words = [[[cps_colour_dark(col) for col in p] + [0] for p in v] for v in pals]
    hwords = [[[cps_colour_dark(col) for col in p] + [0] for p in v] for v in hairs]
    open(os.path.join(out, "player_pal.h"), "w").write(
        "/* Generated by tools/convert/build_palettes3.py from your own FF2 ROM. */\n"
        "#ifndef PLAYER_PAL_H\n#define PLAYER_PAL_H\n"
        "/* [FF2 character: 0 Maki, 1 Haggar, 2 Carlos][variant: 0 FF2's, 1 FF2's second player's, 2 the third]\n"
        " * CPS-1 sprite palette words, pen n = FF2 colour n + 1, pen 15 transparent */\n"
        "extern const unsigned short player_pal[3][3][16];\n"
        "/* the same for the hair pieces (assets.h frame_hair): the hair pens per HAIR in build_palettes3.py */\n"
        "extern const unsigned short player_hair_pal[3][3][16];\n"
        "#endif\n")
    lines = ['#include "player_pal.h"', "const unsigned short player_pal[3][3][16] = {"]
    for c in range(3):
        lines.append("  {")
        for v in range(3):
            lines.append("    {" + ", ".join(f"0x{w:04x}" for w in words[c][v]) + "},")
        lines.append("  },")
    lines += ["};", "const unsigned short player_hair_pal[3][3][16] = {"]
    for c in range(3):
        lines.append("  {")
        for v in range(3):
            lines.append("    {" + ", ".join(f"0x{w:04x}" for w in hwords[c][v]) + "},")
        lines.append("  },")
    open(os.path.join(out, "player_pal.c"), "w").write("\n".join(lines + ["};", ""]))


if __name__ == "__main__":
    main()
