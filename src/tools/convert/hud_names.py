"""Names on the 2-player HUD drawn 1:1: FF2's own BG3 pixels, no widening.

The rest of the 2-player HUD is widened (screen x shows FF2 pixel 2x / 3, build_hud.py); a name is copied pixel for
pixel instead and placed by the FF2 column its field is aligned to, mapped into the widened HUD (FF2 x -> 3x / 2):

  - a player's own name ($82:CBD3, HUD row 0): four words $2800 | tile at column 1 (panel 0) or 18 (panel 1), the
    character's name tiles from its name record $82:EA3F[c] bytes 8-11 (Maki $00-$03, Haggar $04-$07, Carlos
    $08-$0B; bg3_font, $80:A6E7). FF2 starts the field at the portrait's column, so the 32-pixel strip starts at
    that column's mapped left edge (screen x 12 / 216), as the widened portrait below it does.
  - an object panel's name ($82:CDB1, HUD row 3): the record's 10 characters as words at columns 4-13 (player 1's
    panel) or 21-30 (player 2's). The record pads a name with spaces on the left, so FF2's names end at the
    field's right edge; the 80-pixel field is placed by that edge's mapped position (FF2 x 112 -> 168, 248 -> 372).

Each word keeps its tile, flips and palette; colour 0 is transparent.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from snes_ppu import decode_tile  # noqa: E402

CHR_WORD = 0x4000
NAME_TILE = (0x00, 0x04, 0x08)          # FF2 character 0 Maki, 1 Haggar, 2 Carlos: first of its 4 name tiles
NAME_WORD = 0x2800                      # palette 2, no flips
OWN_COL = (1, 18)                       # row 0: the own name's first column, panel 0 / 1
OBJ_FIELD = ((4, 13), (21, 30))         # row 3: an object panel's name field, player 1's / player 2's panel


def word_pixels(vram, w):
    """8 x 8 colours (0-3) of a BG3 tilemap word, flips applied"""
    rows = decode_tile(vram, CHR_WORD * 2 + (w & 0x3FF) * 16, 2)
    if w & 0x4000:
        rows = [r[::-1] for r in rows]
    if w & 0x8000:
        rows = rows[::-1]
    return rows


def own_words(ch):
    return [NAME_WORD | (NAME_TILE[ch] + k) for k in range(4)]


class FlatRow:
    """FF2 words copied 1:1 into screen pixels: px(x, y) -> (colour 0-3, palette) or None outside them"""

    def __init__(self, vram):
        self.vram, self.at = vram, {}

    def put(self, x0, words):
        for k, w in enumerate(words):
            t = word_pixels(self.vram, w)
            for i in range(8):
                self.at[x0 + 8 * k + i] = ([t[y][i] for y in range(8)], (w >> 10) & 7)
        return self

    def px(self, x, y):
        v = self.at.get(x)
        return None if v is None else (v[0][y], v[1])


def own_name(vram, ch, panel):
    """character ch's own name 1:1 on row 0 of panel 0 / 1: (FlatRow, the widened span [lo, hi) it replaces)"""
    col = OWN_COL[panel]
    x0 = 3 * 8 * col // 2
    return FlatRow(vram).put(x0, own_words(ch)), (x0, 3 * 8 * (col + 4) // 2)


def object_name(vram, row, panel):
    """an object panel's name field 1:1 on row 3 (row: FF2's 32 words), right edge at the field's mapped one"""
    a, b = OBJ_FIELD[panel]
    right = 3 * 8 * (b + 1) // 2
    return FlatRow(vram).put(right - 8 * (b - a + 1), row[a:b + 1])
