"""Every sprite frame of FF2's three player characters, from the ROM alone.

usage: python3 -I ff2_player_frames.py <ff2 rom> [<out png> <character> [<scale>]]

Per character c (0 Maki, 1 Haggar, 2 Carlos; the players' type +03):
  graphics address  $82:E80B[c x 3] (24-bit; area.c's eng_gfx_alloc key);
  animations        $82:E660 + c x 2 + id (id = 0, 6, ... $8A: $82:9CA5),
                    the grab $82:E898[c x 8], and the record lists player.c
                    starts by address (moves, knees, throws) that lie in the
                    character's record block (its first record list up to
                    its frame entry table);
  frame entries     every entry the animations name (records followed to the
                    end of the block; a duration-0 record jumps) is
                    "reached"; the character's entry table is the run of
                    8-byte entries from the lowest reached one up and down
                    while an entry's piece list is in bank $84 with 1-40
                    pieces (the tables lie back to back with the next
                    character's records, which fail that test);
  weapon overlays   for each weapon w (0-2) the overlay table
                    $82:E820[(c x 3 + w) x 2] (bank $83); a body frame's
                    first byte (low 6 bits k, 0 none) picks the overlay
                    frame $83:0000 + k x 3 + $82:E832[c x 2] + 2, whose
                    record at table + frame x 4 holds the overlay frame
                    entry (graphics $99:B400; hidden when its byte 3 has
                    bit 7): $82:A072 / $82:A0B7;
  stars overlay     $83:C3F5's first record ($82:A87E), every character.

With <out png> it draws the character's whole entry table in its three
palette sets (FF2's ids $82:E814[c] and [c + 3], and build_palettes3.py's
third look when <assets dir>/player_pal.c is given as PLAYER_PAL), widened
3/2 as the CPS-1 game draws them, entry addresses under each frame; frames
no animation names are marked.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from ff2_sprites import Rom  # noqa: E402

NAMES = ("Maki", "Haggar", "Carlos")
OVERLAY_GFX = 0x99B400
STARS_TABLE = 0x83C3F5
# record lists player.c starts by address (anim_start with a constant):
# moves $0E/$10/$12/$14/$16/$1E/$20/$22/$24, the knees, throws, falls, pickups
RECORD_CONSTANTS = (0x80C0, 0x80FC, 0x8107, 0x816B, 0x81B4, 0x81C7, 0x8607, 0x861E, 0x8647,
                    0x8694, 0x86A3, 0x86BE, 0x86D1, 0x86E4, 0x8ABD, 0x8AD0, 0x8B7B, 0x8B86, 0x8BFE)
ANIM_IDS = range(0, 0x90, 6)


def gfx_address(rom, c):
    a = 0x82E80B + c * 3
    return rom.r16(a) | (rom.r8(a + 2) << 16)


def valid_entry(rom, e):
    if rom.r8(e + 7) != 0x84:
        return False
    plist = rom.r16(e + 5) | 0x840000
    return (plist & 0xFFFF) >= 0x8000 and 1 <= rom.r8(plist) <= 40


def _walk(rom, start, lo, hi):
    """frame entries of the records from start on, inside [lo, hi)"""
    ents, seen, p = set(), set(), start
    while lo <= p < hi and p not in seen:
        seen.add(p)
        e, d = rom.r16(0x830000 | p), rom.r8(0x830000 | (p + 2))
        if d == 0:
            p = e
            continue
        ents.add(0x830000 | e)
        p += 4
    return ents


def anim_starts(rom, c):
    return [rom.r16(0x82E660 + c * 2 + i) for i in ANIM_IDS] + [rom.r16(0x82E898 + c * 8)]


def character(rom, c):
    """{'gfx', 'table' (sorted entries), 'reached' (set), 'overlays' (set),
    'records' (lo, hi)} for FF2 character c"""
    starts = anim_starts(rom, c)
    lo = min(starts)
    first = set()
    for s in starts:                       # the block ends at the entries its lists name
        first |= _walk(rom, s, lo, 0x10000)
    hi = min(e & 0xFFFF for e in first)
    starts += [k for k in RECORD_CONSTANTS if lo <= k < hi]
    reached = set()
    for s in starts:
        reached |= _walk(rom, s, lo, hi)
    e0 = min(reached)
    while valid_entry(rom, e0 - 8):
        e0 -= 8
    e1 = e0
    while valid_entry(rom, e1 + 8):
        e1 += 8
    table = list(range(e0, e1 + 8, 8))
    outside = sorted(e for e in reached if e not in table)
    fad = rom.r16(0x82E832 + c * 2)
    overlays = {}
    for w in range(3):
        ot = rom.r16(0x82E820 + (c * 3 + w) * 2)
        for e in table:
            k = rom.r8(e) & 0x3F
            if not k:
                continue
            f = rom.r8(0x830000 | ((k * 3 + fad + 2) & 0xFFFF))
            rec = 0x830000 | ((ot + f * 4) & 0xFFFF)
            if rom.r8(rec + 3) & 0x80:
                continue
            oe = 0x830000 | rom.r16(rec)
            if valid_entry(rom, oe):
                overlays.setdefault(oe, set()).add(w)
    overlays.setdefault(0x830000 | rom.r16(STARS_TABLE), set()).add("stars")
    return dict(gfx=gfx_address(rom, c), table=table, reached=reached, outside=outside,
                overlays=overlays, records=(lo, hi))


def all_frames(rom, chars=(0, 1, 2)):
    """{(graphics address, frame entry)} of the characters' tables and overlays"""
    out = set()
    for c in chars:
        ch = character(rom, c)
        out |= {(ch["gfx"], e) for e in ch["table"]}
        out |= {(OVERLAY_GFX, e) for e in ch["overlays"]}
    return out


def _player_pal(path, c):
    """build_palettes3.py's player_pal[c][2] as (r, g, b) for colours 1-15"""
    txt = open(path).read()
    body = txt[txt.index("player_pal[3][3][16]"):]
    words = [int(w, 16) for w in re.findall(r"0x([0-9a-fA-F]{4})", body)][:3 * 3 * 16]
    pal = words[(c * 3 + 2) * 16:(c * 3 + 2) * 16 + 15]

    def rgb(w):
        return tuple(((w >> s) & 15) * 17 for s in (8, 4, 0))
    return [rgb(w) for w in pal]


def sheet(rom_path, out, c, scale=2):
    """all of character c's frames in its three palette sets, widened 3/2"""
    sys.path.insert(0, os.path.join(HERE, "..", "convert"))
    from PIL import Image, ImageDraw
    from build_sandbox_assets import frame_pixels, rom_palette
    from cps1_gfx import cps_colour
    rom = Rom(rom_path)
    ch = character(rom, c)
    base = Rom.off(ch["gfx"])
    sets = [rom_palette(rom, rom.r8(0x82E814 + c)), rom_palette(rom, rom.r8(0x82E814 + c + 3))]
    pp = os.environ.get("PLAYER_PAL")
    if pp:
        sets.append(_player_pal(pp, c))

    def cps(col):                      # CPS-1's 4-bit colour, as the game shows it
        w = cps_colour(col)
        return tuple(((w >> s) & 15) * 17 for s in (8, 4, 0))
    sets = [[cps(col) for col in s] if i < 2 else s for i, s in enumerate(sets)]
    frames = []
    for e in ch["table"]:
        src, _, _ = frame_pixels(rom, base, e)
        frames.append((e, src))
    cell_w = max((max(k[0] for k in s) - min(k[0] for k in s) + 1) * 3 // 2 + 2 for _, s in frames if s)
    cell_h = max(max(k[1] for k in s) - min(k[1] for k in s) + 1 for _, s in frames if s) + 12
    cols = 12
    rows = -(-len(frames) // cols)
    W, H = cols * cell_w, len(sets) * (rows * cell_h + 14)
    img = Image.new("RGB", (W, H), (40, 40, 48))
    dr = ImageDraw.Draw(img)
    for si, pal in enumerate(sets):
        y_set = si * (rows * cell_h + 14)
        dr.text((2, y_set + 2), f"{NAMES[c]} set {si}" + ("" if si < 2 else " (third look)"), fill=(255, 255, 255))
        for n, (e, src) in enumerate(frames):
            cx, cy = (n % cols) * cell_w, y_set + 14 + (n // cols) * cell_h
            if not src:
                continue
            x0, y0 = min(k[0] for k in src), min(k[1] for k in src)
            x1 = max(k[0] for k in src)
            for X in range(((x1 - x0 + 1) * 3 + 1) // 2):
                for y in range(y0, max(k[1] for k in src) + 1):
                    v = src.get((x0 + (2 * X) // 3, y))
                    if v:
                        img.putpixel((cx + 1 + X, cy + (y - y0)), pal[v - 1])
            tag = f"{e & 0xFFFF:04X}" + ("" if e in ch["reached"] else "*")
            dr.text((cx + 1, cy + cell_h - 11), tag, fill=(255, 255, 0) if e in ch["reached"] else (255, 96, 96))
    if scale != 1:
        img = img.resize((W * scale, H * scale), Image.NEAREST)
    img.save(out)
    return ch


def main():
    rom = Rom(sys.argv[1])
    for c in range(3):
        ch = character(rom, c)
        t = ch["table"]
        print(f"{NAMES[c]}: graphics ${ch['gfx']:06X}, records ${ch['records'][0]:04X}-${ch['records'][1]:04X}, "
              f"entry table ${t[0]:06X}-${t[-1]:06X} ({len(t)}), reached {len(ch['reached'])}, "
              f"not reached {', '.join(f'${e & 0xFFFF:04X}' for e in t if e not in ch['reached']) or '-'}, "
              f"reached outside the table {ch['outside'] or '-'}, weapon/stars overlay entries {len(ch['overlays'])}: "
              + ", ".join(f"${e & 0xFFFF:04X}" for e in sorted(ch["overlays"])))
    if len(sys.argv) > 3:
        sheet(sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]) if len(sys.argv) > 4 else 2)


if __name__ == "__main__":
    main()
