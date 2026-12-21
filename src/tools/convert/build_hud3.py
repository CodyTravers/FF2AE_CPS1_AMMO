"""The 3-player HUD layout's tiles for the CPS-1 text layer (scroll1), at CPS-1 pixels.

usage: python3 -I build_hud3.py --rom <ff2 rom> [--slots <portrait slots table>] <assets dir>
(the BG3 characters and portraits from the ROM, b_hud_rom.py, the portrait slots as
tools/rombuild/recorded/b_hud_slots.tsv records them; per FF2 character (0 Maki, 1 Haggar, 2 Carlos)
the name tiles and portrait id from its name record $82:EA3F[c], as FF2's $82:CBD3 writes them for
player slot 1)

Run after build_hud.py, build_title.py and build_clear.py: the tiles go after
theirs (scroll1 codes and palettes, read from their .c / .h files), so the
2-player HUD's, the title card's and the stage clear's outputs stay as they
are. With three players the HUD is one row of three panels and the clock
(game/engine/hud.c, hud3_*), each cell one FF2 HUD word drawn unwidened:
  - every word the layout can show (tools/convert/hud_enum.c, argument 3)
    becomes one scroll1 code holding its tile with its flips in both halves
    (so it shows at either column parity); the word's palette is the cell's
    (scroll1 palettes 0-7 are FF2's HUD palettes, build_hud.py);
  - the player's name and portrait (BG3 $04-$07, $10-$13 in player 1's
    words) depend on the character: FF2 keeps the three names' tiles in
    VRAM (Haggar $04-$07, Maki $00-$03, Carlos $08-$0B) and writes the
    player's into HUD row 0, and loads the portrait into the slot's tiles
    ($10-$13 for player 1, $14-$17 for player 2). Per character, as in
    player slot 1: its name tiles from its name record, its portrait in the
    slot's tiles; each character's eight tiles get codes;
  - the object panel portraits (ids 0-31 from $7F:D800 as the boot unpacks it,
    id 32 the knock-out icon) become 16 x 16 sprites (sprite palettes 30 and
    31 as the 2-player HUD's), after the 2-player HUD's portrait sprites;
  - player 3's health bar and object bar take two new scroll1 palettes (FF2's
    palettes 4 and 6), whose colour 2 the platform sets as for players 1-2.

Writes the tiles into <assets dir>/gfx.bin and hud3_assets.h / hud3_assets.c.
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
from build_hud import CHR_WORD, word_pixels  # noqa: E402
from cps1_gfx import encode_8_pair, encode_16  # noqa: E402
from snes_ppu import decode_tile  # noqa: E402
from cps1_board import board  # noqa: E402

BOARD = board()   # the graphics layout (cps1_board.py, CPS1_BOARD)
SC1_LAST = BOARD.last("sc1") - 1   # the last code stays the blank (transparent) tile
SPR_LAST = BOARD.last("spr")
NAME_TILES = (0x04, 0x05, 0x06, 0x07)       # player 1's words
PORTRAIT_TILES = (0x10, 0x11, 0x12, 0x13)
SLOT_FACES = {1: (0x10, 0x11, 0x12, 0x13), 2: (0x14, 0x15, 0x16, 0x17)}


def scroll1_used(out):
    """the last scroll1 code and palette the earlier HUD, title and clear outputs use"""
    last = BOARD.first("sc1")
    for f in ("hud_assets.c", "title_assets.c", "clear_assets.c"):
        s = open(os.path.join(out, f)).read()
        codes = [int(x, 16) for x in re.findall(r"0x(4[4-9a-b][0-9a-f]{2})\b", s)]
        last = max([last] + [c for c in codes if c != BOARD.blank["sc1"]])
    h = open(os.path.join(out, "clear_assets.h")).read()
    pal = int(re.search(r"CLEAR_PAL0 (\d+)", h).group(1)) + int(re.search(r"CLEAR_PALS (\d+)", h).group(1))
    return last, pal


def flipped(rows, w):
    if w & 0x4000:
        rows = [r[::-1] for r in rows]
    if w & 0x8000:
        rows = rows[::-1]
    return rows


def main():
    args = sys.argv[1:]
    # BG3 characters and portraits from ff2.sfc (b_hud_rom.py), the portrait slots from the recorded table,
    # each character's name tiles and portrait id from its name record ($82:CBD3)
    import b_hud_rom
    rom_path, slots, args = b_hud_rom.rom_args(args)
    out = args[0]
    rom = b_hud_rom.fi.load_rom(rom_path)
    vram = b_hud_rom.hud_vram(rom, b_hud_rom.load_slots(slots or b_hud_rom.DEFAULT_SLOTS))
    wram = b_hud_rom.boot_wram(rom)
    tfile = os.path.join(out, "hud_template.txt")
    tool = os.path.join(ROOT, "out", "harness", "hud_enum")
    os.makedirs(os.path.dirname(tool), exist_ok=True)
    subprocess.run(["gcc", "-std=c99", "-O2", "-o", tool, os.path.join(HERE, "hud_enum.c"),
                    os.path.join(ROOT, "game", "engine", "hud.c")], check=True)
    res = subprocess.run([tool, rom_path, tfile, "3"], check=True, capture_output=True, text=True)
    words = sorted({int(l.split()[1], 16) for l in res.stdout.splitlines() if l.startswith("word3 ")})
    dyn = set(NAME_TILES) | set(PORTRAIT_TILES)
    dyn_flips = {}
    for w in words:
        if (w & 0x3FF) in dyn:
            dyn_flips.setdefault(w & 0x3FF, set()).add(w & 0xC000)
    if any(len(f) != 1 for f in dyn_flips.values()) or sorted(dyn_flips) != sorted(dyn):
        raise SystemExit(f"unexpected name / portrait words: {dyn_flips}")

    last, pal0 = scroll1_used(out)
    first = last + 1
    gfx_path = os.path.join(out, "gfx.bin")
    gfx = BOARD.load_gfx(gfx_path)
    codes, table = {}, {}
    code = first

    def put(pix):
        nonlocal code
        key = tuple(tuple(r) for r in pix)
        if key not in codes:
            if code > SC1_LAST:
                raise SystemExit("scroll1 region full")
            p = [[15 if c == 0 else c for c in r] for r in pix]
            BOARD.put(gfx, "sc1", code, encode_8_pair(p, p))
            codes[key] = code
            code += 1
        return codes[key]

    for w in words:                     # $04-$07 here are Haggar's name tiles (object panels naming him)
        table[(w & 0x3FF) | ((w >> 4) & 0xC00)] = put(word_pixels(vram, w))
    char_codes = []
    for c in range(3):
        # FF2 with character c in player slot 1: its name tiles in row 0, its portrait in the slot's tiles
        names, pid = b_hud_rom.char_tiles(rom, c)
        v = b_hud_rom.hud_vram(rom, {0: pid})
        faces = SLOT_FACES[1]
        row = []
        for src, dst in list(zip(names, NAME_TILES)) + list(zip(faces, PORTRAIT_TILES)):
            f = next(iter(dyn_flips[dst]))
            row.append(put(flipped(decode_tile(v, CHR_WORD * 2 + src * 16, 2), f)))
        char_codes.append(row)

    # object panel portraits: native 16 x 16 sprites after the 2-player HUD's
    hh = open(os.path.join(out, "hud_assets.h")).read()
    spr0 = int(re.search(r"HUD_PORTRAIT_CODE 0x([0-9a-f]+)", hh).group(1), 16) + 66
    for pid in range(33):
        if pid < 32:
            src = wram[0x1D800 + pid * 64:0x1D800 + pid * 64 + 64]
            t4 = [decode_tile(src, k * 16, 2) for k in range(4)]
        else:
            t4 = [decode_tile(vram, CHR_WORD * 2 + (0x0C + k) * 16, 2) for k in range(4)]
        img = [[15] * 16 for _ in range(16)]
        for n, t in enumerate(t4):
            for y in range(8):
                for x in range(8):
                    if t[y][x]:
                        img[(n >> 1) * 8 + y][(n & 1) * 8 + x] = t[y][x]
        BOARD.put(gfx, "spr", spr0 + pid, encode_16(img))
    spr_end = spr0 + 33
    if spr_end - 1 > SPR_LAST:
        raise SystemExit("sprite region full")
    open(gfx_path, "wb").write(gfx)

    # player 3's bar palettes: FF2's HUD palettes 4 and 6 (scroll1 palettes 4, 6)
    m = re.search(r"palette_sc1\[512\] = \{(.*?)\};", open(os.path.join(out, "hud_assets.c")).read(), re.S)
    sc1 = [int(x, 16) for x in re.findall(r"0x([0-9a-f]{4})", m.group(1))]
    pal_words = sc1[4 * 16:5 * 16] + sc1[6 * 16:7 * 16]
    if pal0 + 2 > 32:
        raise SystemExit("scroll1 palettes full")

    def c_array(ctype, name, vals, fmt, per=8):
        lines = [f"const {ctype} {name}[{len(vals)}] = {{"]
        for i in range(0, len(vals), per):
            lines.append("  " + ", ".join(fmt(v) for v in vals[i:i + per]) + ",")
        return "\n".join(lines + ["};"])

    lut = [0] * 4096
    for k, v in table.items():
        lut[k] = v
    open(os.path.join(out, "hud3_assets.h"), "w").write(
        "/* Generated by tools/convert/build_hud3.py from your own FF2 dump. */\n"
        "#ifndef HUD3_ASSETS_H\n#define HUD3_ASSETS_H\n"
        "/* scroll1 code of an FF2 HUD word: index (word & $3FF) | (word >> 4 & $C00), 0 none */\n"
        "extern const unsigned short hud3_code[4096];\n"
        "/* per FF2 character (0 Maki, 1 Haggar, 2 Carlos): codes of the name tiles $04-$07 and the\n"
        " * portrait tiles $10-$13 as player 1's words show them */\n"
        "extern const unsigned short hud3_char_code[3][8];\n"
        f"#define HUD3_SC1_FIRST 0x{first:04x}\n#define HUD3_SC1_END 0x{code:04x}   /* first scroll1 code after the 3-player HUD's */\n"
        f"#define HUD3_PAL_OWN3 {pal0}        /* scroll1 palette of player 3's bar (FF2 palette 4) */\n"
        f"#define HUD3_PAL_OBJ3 {pal0 + 1}        /* of its object bar (FF2 palette 6) */\n"
        f"#define HUD3_SC1_PALS {pal0 + 2}        /* scroll1 palettes in use after the 3-player HUD's */\n"
        "extern const unsigned short hud3_pal[32];      /* scroll1 palettes HUD3_PAL_OWN3, HUD3_PAL_OBJ3 */\n"
        f"#define HUD3_PORTRAIT_CODE 0x{spr0:04x}   /* 16 x 16 sprite of portrait id k at + k; id 32: the knock-out icon */\n"
        f"#define HUD3_SPR_END 0x{spr_end:04x}       /* first sprite code after them */\n"
        "#endif\n")
    open(os.path.join(out, "hud3_assets.c"), "w").write(
        '#include "hud3_assets.h"\n'
        + c_array("unsigned short", "hud3_code", lut, lambda v: f"0x{v:04x}", 16) + "\n"
        + "const unsigned short hud3_char_code[3][8] = {\n"
        + "".join("  {" + ", ".join(f"0x{v:04x}" for v in r) + "},\n" for r in char_codes) + "};\n"
        + c_array("unsigned short", "hud3_pal", pal_words, lambda v: f"0x{v:04x}") + "\n")
    print(f"HUD 3P: {len(words)} words, {code - first} scroll1 codes (0x{first:04x}-0x{code - 1:04x}), "
          f"palettes {pal0}-{pal0 + 1}, portrait sprites 0x{spr0:04x}-0x{spr_end - 1:04x}")


if __name__ == "__main__":
    main()
