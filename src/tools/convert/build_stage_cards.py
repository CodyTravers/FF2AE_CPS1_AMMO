"""FF2's title card and stage clear of a later stage (stage 2 on) for the CPS-1 text layer (scroll1),
widened, as build_title.py and build_clear.py draw stage 1's, added to an asset folder without
changing anything in it.

usage: python3 -I build_stage_cards.py <ff2 rom> <assets dir> --rom --card <stage>... [--clear <stage>]...
           [--car] [--go] [--rescue]

Card: the HDMA table's writes are the same for every stage (build_title.title_frames), so the patterns
(which picture lines each 8-line screen row shows) and the per-frame states are stage 1's
(title_states); only the picture (BG3 rows 23-31 with the card's picture up and its name typed), the
name ($82:E8DA[the stage's text index x 4]: its letters and VRAM position) and the flag's three blink
palettes ($D745 0-4, 5-6, 7-10) are the stage's. Clear: keys, states, patterns and the six palette
states as build_clear.py takes them.

Tiles go into scroll1's extension ranges after stage 1's card and clear (CLEAR_SC1_END of
clear_assets.h), one tile a unit (cps1_board.Sc1Tiles; LATER_SC1_END of cards_assets.h is the next
free code), patterns in the columns the stage's
picture covers (stage 2's Paris is wider than stage 1's map). Each stage's card and clear
reload scroll1 palettes 16-19 when they start (stage 1's card uses 16-17, its clear 18-19; the
3-player HUD's are 20 on).

--car: the bonus stages' messages (BONUS STAGE, BREAK CAR!, READY, START, TIME OVER, PERFECT, WINNER:
$82:C9CC writes them in big letters into a buffer that $82:C991 sends to BG3 rows 7-8), each (string,
column, attribute) the car's code uses drawn with the font and colours of the bonus stage's play screen,
as scroll1 rows 11-12.

--go: FF2's GO sign ($82:9AD5: three BG3 rows of four words from the table $82:E5BA + X at the VRAM word
$D62B, queued for the next NMI; X = 0 the letters GO, $18 the right arrow, $30 the down arrow, $48 the up
arrow (the down arrow's tiles flipped both ways), $60 blank), widened as the HUD is: FF2 column 2k is
scroll1 column 8 + 3k, BG3 row r scroll1 row 4 + r. Every position $82:9A3D gives ($4D9A, $4E8E, $4CAE)
is at an even column, so each entry is 3 rows of 6 cells, the first at an odd scroll1 column. Tiles from
the play screen's BG3 characters ($E4-$FC), pens = FF2 colours 1-3 in scroll1 palette 0 (the HUD's BG3
palette 0).

--rescue: area 22's clear text (rescue_text).

Every input comes from ff2.sfc (c_cards_rom.py: the card's and the clear's VRAM and blink states,
$82:C604's table writes, the play screens' VRAM and palettes; the areas of the bonus stage, area 22's clear
and the GO sign's play screen from tools/rombuild/recorded/c_moments.tsv). card_capture, clear_capture and
dump_inputs read the same inputs from Mesen presentation captures (pres/pres.tsv, video/f*.vram / .cgram)
and dumps for tools/rombuild/c_check_cards.py.

Writes cards_assets.h / cards_assets.c: per stage StageCard (the card's rows, name, palettes;
the clear's keys, states, rows, text, palettes), the bonus stages' messages.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from build_title import (BOARD, MAP_LINES, MAP_ROW, MAP_WORD, STATES, bg3_rows, key_of, lorom, row_lines,  # noqa: E402
                         title_frames, widen)
from build_clear import TEXT_ROW, read_pres, table_values  # noqa: E402
from cps1_gfx import cps_colour  # noqa: E402
from cps1_board import Sc1Tiles  # noqa: E402
from snes_ppu import palette  # noqa: E402

PAL0, PAL_MAX = 16, 4                   # scroll1 palettes 16-19 (see the module doc)
SC1_RANGES = BOARD.sc1_ext()                  # the extension ranges, used in turn
SC1_FIRST = SC1_RANGES[0][0] if SC1_RANGES else None
STAGE_AREA = {2: 3, 3: 7, 4: 9, 5: 12, 6: 17}    # a stage's first area ($84:C128 gives its text index)
CLEAR_AREA = {2: 5, 3: 8, 4: 10, 5: 16, 6: 21}   # its last (a capture may run on into the next stage's card)


class Tiles:
    """a set of scroll1 cells' tiles (cps1_board.Sc1Tiles: one tile a unit, in both halves, from `first`),
    palettes shared; Tiles.gfx: the graphics region they are written into"""
    gfx = None

    def __init__(self, first):
        self.units, self.tiles, self.pals = Sc1Tiles(BOARD, Tiles.gfx, first), set(), []

    def pal_for(self, idxs):
        for n, p in enumerate(self.pals):
            if idxs <= set(p):
                return n
        for n, p in enumerate(self.pals):
            if len(set(p) | idxs) <= 15:
                p.extend(sorted(idxs - set(p)))
                return n
        self.pals.append(sorted(idxs))
        return len(self.pals) - 1

    def put(self, px, col):
        idxs = {c for r in px for c in r if c is not None}
        if not idxs:
            return (BOARD.blank["sc1"], 0)
        n = self.pal_for(idxs)
        pix = tuple(tuple(15 if c is None else self.pals[n].index(c) for c in r) for r in px)
        self.tiles.add(pix)
        return (self.units.put(pix, col), PAL0 + n)

    def write(self, gfx):
        assert gfx is Tiles.gfx
        if len(self.pals) > PAL_MAX:
            raise SystemExit(f"{len(self.pals)} scroll1 palettes: more than {PAL_MAX}")
        return self.units.write()


def cg(pc):
    return None if pc is None else pc[0] * 4 + pc[1]


def frames_by_step(pres, step, vid):
    return [f for f in sorted(pres) if int(pres[f][8]) == step and os.path.exists(os.path.join(vid, f"f{f:06d}.vram"))]


def card_capture(stage, cap):
    """A card's inputs from its capture: the VRAM of the last frame of step $0A (the name typed whole), the
    CGRAM of the first frame in each blink state, and where they came from."""
    pres = read_pres(os.path.join(cap, "pres", "pres.tsv"))
    vid = os.path.join(cap, "video")
    area = STAGE_AREA[stage]
    pres = {f: r for f, r in pres.items() if int(r[5]) == area}
    start = min(f for f, r in pres.items() if int(r[8]) == 0x02)      # the card's first step (the last stage's
    pres = {f: r for f, r in pres.items() if f >= start}                # clear may still blink in the area's first frames)
    a_frames = frames_by_step(pres, 0x0A, vid)
    vram = open(os.path.join(vid, f"f{a_frames[-1]:06d}.vram"), "rb").read()   # the name typed whole
    cgs = {}
    for f in a_frames:                                  # the flag's blink: count 0-4, 5-6, 7-10
        cnt = int(pres[f][9]) & 0xFF
        cgs.setdefault(2 if cnt >= 7 else 1 if cnt >= 5 else 0, f)
    if len(cgs) != 3:
        raise SystemExit(f"stage {stage} card: blink states in the capture: {sorted(cgs)}")
    return (vram, [open(os.path.join(vid, f"f{cgs[k]:06d}.cgram"), "rb").read() for k in range(3)],
            f"picture from f{a_frames[-1]}, blink palettes from {[cgs[k] for k in range(3)]}")


def card_rom(r, stage):
    """The same from ff2.sfc (c_cards_rom: the stage's first area)."""
    import c_cards_rom as cr
    area = STAGE_AREA[stage]
    return (cr.card_vram(r, area), [cr.card_cgram(r, area, k) for k in range(3)],
            "picture and blink palettes from ff2.sfc")


def card(rom, stage, inputs, first, title_c, report):
    area = STAGE_AREA[stage]
    tix = rom[lorom(0x84, 0xC128) + area] & 0x1F
    vram, cg_states, source = inputs
    pic = widen(bg3_rows(vram, MAP_ROW, MAP_LINES // 8))
    o = lorom(0x82, 0xE8DA + tix * 4)
    tptr, tvram = rom[o] | (rom[o + 1] << 8), rom[o + 2] | (rom[o + 3] << 8)
    text = rom[lorom(0x82, tptr) + 1:lorom(0x82, tptr) + 1 + rom[lorom(0x82, tptr)]]
    trow, tcol = (tvram - MAP_WORD) >> 5, tvram & 31
    name_full = bg3_rows(vram, trow, 2)
    frames = title_frames()
    pats = {}
    for _, v in frames:
        for row in range(2, 12):
            l = row_lines(v, row)
            if any(x >= 0 for x in l):
                pats[key_of(l)] = l
    keys = sorted(pats)
    keys1 = [int(v, 16) for v in re.findall(r"0x([0-9a-f]{8})UL", re.search(r"title_keys\[\d+\] = \{(.*?)\};", title_c, re.S).group(1))]
    if keys != keys1:
        raise SystemExit("the card's patterns differ from stage 1's (title_keys)")
    used = [X for X in range(48) if any(pic[y][X * 8 + i] for y in range(MAP_LINES) for i in range(8))]
    col0, ncols = used[0], used[-1] + 1 - used[0]
    t = Tiles(first)
    rows = [[t.put([[cg(pic[y][X * 8 + i]) if y >= 0 else None for i in range(8)] for y in pats[k]], 8 + X)
             for X in range(col0, col0 + ncols)] for k in keys]
    tx0, tx1 = (tcol * 8 * 3) // 2 // 8, ((tcol + len(text)) * 8 * 3 + 15) // 2 // 8
    names = []
    for n in range(len(text) + 1):
        img = [[name_full[y][x] if tcol * 8 <= x < (tcol + n) * 8 else None for x in range(256)] for y in range(16)]
        w = widen(img)
        names.append([[t.put([[cg(w[r * 8 + y][X * 8 + i]) for i in range(8)] for y in range(8)], 8 + X)
                       for X in range(tx0, tx1)] for r in range(2)])
    pal_words = []
    for k in range(3):
        cp = palette(cg_states[k])
        for p in t.pals:
            pal_words += [cps_colour(cp[i]) for i in p] + [0] * (16 - len(p))
    report.append(f"stage {stage} card: text index {tix} '{text.decode('latin-1')}', {source}, "
                  f"{len(keys)} patterns x {ncols} columns, "
                  f"name {len(text)} letters x {tx1 - tx0} columns, {len(t.pals)} palettes")
    return t, dict(col0=8 + col0, cols=ncols, rows=[w for r in rows for c in r for w in c], text=[w for n in names for r in n for c in r for w in c],
                   text_len=len(text), text_row=trow + 4, text_col0=8 + tx0, text_cols=tx1 - tx0, pals=len(t.pals),
                   pal=pal_words)


def clear_capture(stage, cap):
    """A clear's inputs from its capture: the frames' (step, word, table) in order (None where the clear's
    table is not on), the VRAM of the picture frames (the first of step 6 whose BG3 picture rows the DMA queue
    has filled with step 4's jobs, and the first of step $0A) and of the text
    frame (the most text pixels among the first 40 of step $0A), the CGRAM of the six blink states, and where
    they came from."""
    pres = {f: r for f, r in read_pres(os.path.join(cap, "pres", "pres.tsv")).items() if int(r[5]) == CLEAR_AREA[stage]}
    vid = os.path.join(cap, "video")
    six = frames_by_step(pres, 6, vid)
    ten = frames_by_step(pres, 0x0A, vid)

    def pic_px(f):                                    # step 4's jobs land some frames into step 6
        return any(p for r in bg3_rows(open(os.path.join(vid, f"f{f:06d}.vram"), "rb").read(), MAP_ROW,
                                       MAP_LINES // 8) for p in r)
    six = [f for f in six if pic_px(f)]
    vrams = [open(os.path.join(vid, f"f{f:06d}.vram"), "rb").read() for f in (six[0], ten[0])]
    calls = []
    for fr in sorted(pres):
        if not (int(pres[fr][7], 16) & 4) or int(pres[fr][8]) > 0x0A:
            calls.append(None)
            continue
        calls.append((int(pres[fr][8]), int(pres[fr][9]), table_values(pres[fr][15])))

    def text_px(f):                                   # the text lands in VRAM some frames into step $0A
        rows = bg3_rows(open(os.path.join(vid, f"f{f:06d}.vram"), "rb").read(), TEXT_ROW, 2)
        return sum(1 for r in rows for p in r if p)
    tf = max(ten[:40], key=text_px)
    vt = open(os.path.join(vid, f"f{tf:06d}.vram"), "rb").read()
    cg_frames = {}
    for fr in sorted(pres):
        path = os.path.join(vid, f"f{fr:06d}.cgram")
        if int(pres[fr][8]) != 0x0A or not os.path.exists(path):
            continue
        cnt, tick = int(pres[fr][9]) & 0xFF, int(pres[fr][6])
        cg_frames.setdefault((2 if cnt >= 7 else 1 if cnt >= 5 else 0) + 3 * (((tick - 1) >> 4) & 1), fr)
    if len(cg_frames) != 6:
        raise SystemExit(f"stage {stage} clear: blink states in the capture: {sorted(cg_frames)}")
    cgs = [open(os.path.join(vid, f"f{cg_frames[k]:06d}.cgram"), "rb").read() for k in range(6)]
    return (calls, vrams, vt, cgs, f"picture f{six[0]}, text f{tf}",
            f"palette states {[cg_frames[k] for k in range(6)]}")


def clear_rom(r, stage):
    """The same from ff2.sfc (c_cards_rom: the stage's last area; both pictures after step 4's jobs)."""
    import c_cards_rom as cr
    area = CLEAR_AREA[stage]
    vram = cr.clear_vram(r, area)
    return (cr.clear_calls(), [vram, vram], vram, [cr.clear_cgram(r, area, k % 3, k // 3) for k in range(6)],
            "picture and text from ff2.sfc", "palette states from ff2.sfc")


def clear(stage, inputs, first, report):
    calls, vrams, vt, cg_states, pic_source, pal_source = inputs
    pics = [widen(bg3_rows(v, MAP_ROW, MAP_LINES // 8)) for v in vrams]
    frames, prev = [], None
    for call in calls:
        if call is None:
            prev = None
            continue
        step, word, v = call
        if v != prev or step >= 8:
            frames.append(((step << 8) | (word & 0xFF if step < 8 else 0), 1 if step >= 8 else 0, v))
        prev = v
    states = {}
    for key, pic, v in frames:
        states.setdefault(key, (pic, v))
    pats = {}
    for pic, v in states.values():
        for row in range(2, 12):
            l = row_lines(v, row)
            if any(x >= 0 for x in l):
                pats[(pic, key_of(l))] = (pic, l)
    pkeys = sorted(pats)
    used = [X for X in range(48) if any(p[y][X * 8 + i] for p in pics for y in range(MAP_LINES) for i in range(8))]
    col0, ncols = used[0], used[-1] + 1 - used[0]
    t = Tiles(first)
    rows = [[t.put([[cg(pics[pats[pk][0]][y][X * 8 + i]) if y >= 0 else None for i in range(8)] for y in pats[pk][1]],
                   8 + X) for X in range(col0, col0 + ncols)] for pk in pkeys]
    tw = widen(bg3_rows(vt, TEXT_ROW, 2))
    tcols = [X for X in range(48) if any(tw[y][X * 8 + i] for y in range(16) for i in range(8))]
    t0, t1 = tcols[0], tcols[-1] + 1
    text = [[t.put([[cg(tw[r * 8 + y][X * 8 + i]) for i in range(8)] for y in range(8)], 8 + X) for X in range(t0, t1)]
            for r in range(2)]
    pal_words = []
    for k in range(6):
        cp = palette(cg_states[k])
        for p in t.pals:
            pal_words += [cps_colour(cp[i]) for i in p] + [0] * (16 - len(p))
    keys = sorted(states)
    st = []
    for k in keys:
        pic, v = states[k]
        for row in range(2, 12):
            l = row_lines(v, row)
            st.append(pkeys.index((pic, key_of(l))) + 1 if any(x >= 0 for x in l) else 0)
        top = (17 + v[0]) & 0xFF
        st.append((top + 7) >> 3 if top < 32 else 4)
    report.append(f"stage {stage} clear: {len(keys)} table states, {len(pkeys)} patterns, {pic_source} "
                  f"({t1 - t0} columns), {pal_source}, {len(t.pals)} palettes")
    return t, dict(col0=8 + col0, cols=ncols, keys=keys, states=st, rows=[w for r in rows for c in r for w in c],
                   text=[w for r in text for c in r for w in c], text_col0=8 + t0, text_cols=t1 - t0, pals=len(t.pals),
                   pal=pal_words)


# the bonus stages' messages ($82:C9CC: a string of bank $82 at buffer column X / 2, attribute Y >> 1; big
# letters of 2 x 2 tiles from $82:E937[char], a space one column; $82:C991 sends the buffer's rows to BG3
# rows 7-8): every (string, X, Y) the car's code ($81:E3C2-$81:E627) writes, and player 3's WINNER in the
# centre (car.c winner3: a 3-player game)
CAR_TEXT = [(0xFA36, 0x0C, 0x20), (0xFA42, 0x10, 0x20), (0xFA42, 0x10, 0x30), (0xFA72, 0x0E, 0x20), (0xFA72, 0x0E, 0x30),
            (0xFA4D, 0x16, 0x20), (0xFA53, 0x16, 0x28), (0xFA59, 0x10, 0x30), (0xFA63, 0x14, 0x20),
            (0xFA6B, 0x04, 0x20), (0xFA6B, 0x24, 0x20), (0xFA6B, 0x14, 0x20)]
CAR_ROW = 7                                       # BG3 rows 7-8: scroll1 rows 11-12


def text_words(rom, s, X, Y):
    """$82:C9CC's buffer (2 rows of 32 words) for string s at byte offset X, attribute Y >> 1"""
    buf = [0] * 64
    o = lorom(0x82, s)
    while rom[o]:
        ch = rom[o]
        if ch != 0x20:
            w = ((((Y >> 1) << 8) | rom[lorom(0x82, 0xE937) + ch]) << 1) & 0xFFFF
            c = X // 2
            buf[c], buf[c + 1], buf[32 + c], buf[32 + c + 1] = w, w + 1, w + 0x10, w + 0x11
            X += 4
        else:
            X += 2
        o += 1
    return buf


def words_pixels(vram, buf, rows):
    """(palette, colour) or None per pixel of BG3 words (32 a row), as bg3_rows draws the tilemap"""
    from snes_ppu import decode_tile
    img = [[None] * 256 for _ in range(rows * 8)]
    for r in range(rows):
        for c in range(32):
            w = buf[r * 32 + c]
            t = decode_tile(vram, (0x4000 * 2 + (w & 0x3FF) * 16) & 0xFFFF, 2)
            if w & 0x4000:
                t = [x[::-1] for x in t]
            if w & 0x8000:
                t = t[::-1]
            for y in range(8):
                for x in range(8):
                    if t[y][x]:
                        img[r * 8 + y][c * 8 + x] = ((w >> 10) & 7, t[y][x])
    return img


def dump_inputs(base):
    """(VRAM, CGRAM, name) of a dump"""
    return open(base + ".vram", "rb").read(), open(base + ".cgram", "rb").read(), os.path.basename(base)


def car_text(rom, inputs, first, report):
    vram, cgram, source = inputs
    t = Tiles(first)
    cells = []
    for s, X, Y in CAR_TEXT:
        w = widen(words_pixels(vram, text_words(rom, s, X, Y), 2))
        cells += [c for r in range(2) for X8 in range(48)
                  for c in t.put([[cg(w[r * 8 + y][X8 * 8 + i]) for i in range(8)] for y in range(8)], 8 + X8)]
    cp = palette(cgram)
    pal = []
    for p in t.pals:
        pal += [cps_colour(cp[i]) for i in p] + [0] * (16 - len(p))
    report.append(f"bonus stage messages: {len(CAR_TEXT)} (string, column, attribute) variants from "
                  f"{source}, {len(t.pals)} palettes")
    return t, dict(cells=cells, pal=pal, pals=len(t.pals))


RESCUE_ROW = 10                                   # $82:C718's BG3 rows ($82:C991 to VRAM word $4D40)


def rescue_text(inputs, first, report):
    """Area 22's clear text ($82:C718 from camera program 64: "ROUND 6 CLEAR", its stage digit put in by
    $82:C9F8): BG3 rows 10-11 of a screen that shows it, in both of its attributes ($24: BG3 palette 1, $28:
    palette 2, by $ADC8 bit 4), each as 2 rows x 48 scroll1 cells, palettes from the screen's CGRAM"""
    vram, cgram, source = inputs
    buf = [vram[0x4C00 * 2 + (RESCUE_ROW * 32 + i) * 2] | vram[0x4C00 * 2 + (RESCUE_ROW * 32 + i) * 2 + 1] << 8
           for i in range(64)]
    if not any(buf):
        raise SystemExit(f"--rescue: {source} has no text in BG3 rows 10-11")
    t = Tiles(first)
    cells = []
    for y in (0x24, 0x28):
        b = [(w & ~0x1C00) | ((y >> 2) & 7) << 10 if w else 0 for w in buf]
        w = widen(words_pixels(vram, b, 2))
        cells += [c for r in range(2) for X8 in range(48)
                  for c in t.put([[cg(w[r * 8 + yy][X8 * 8 + i]) for i in range(8)] for yy in range(8)], 8 + X8)]
    cp = palette(cgram)
    pal = []
    for p in t.pals:
        pal += [cps_colour(cp[i]) for i in p] + [0] * (16 - len(p))
    report.append(f"area 22's clear text: 2 attributes from {source}, {len(t.tiles)} scroll1 tiles, "
                  f"{len(t.pals)} palettes")
    return t, dict(cells=cells, pal=pal, pals=len(t.pals))


GO_TABLE = 0xE5BA                                 # bank $82: 5 entries of 3 rows x 4 words
GO_ENTRIES = 5


def go_sign(rom, inputs, first, report):
    vram, _, source = inputs
    t = Tiles(first)
    t.pals = [[0, 1, 2, 3]]                         # palette n = 0 holds FF2 colour c at pen c
    cells = []
    for e in range(GO_ENTRIES):
        o = lorom(0x82, GO_TABLE + e * 0x18)
        buf = [0] * 96
        for r in range(3):
            for c in range(4):
                buf[r * 32 + c] = rom[o + r * 8 + c * 2] | rom[o + r * 8 + c * 2 + 1] << 8
        img = words_pixels(vram, buf, 3)
        if any(p is not None and p[0] != 0 for row in img for p in row):
            raise SystemExit("GO sign: a word outside BG3 palette 0")
        w = widen(img)
        for r in range(3):
            for X8 in range(6):
                code, _ = t.put([[cg(w[r * 8 + y][X8 * 8 + i]) for i in range(8)] for y in range(8)], 1 + X8)
                cells += [code, 0]
    report.append(f"GO sign: {GO_ENTRIES} entries of 3 x 6 cells from {source}, "
                  f"{len(t.tiles)} scroll1 tiles, palette 0")
    return t, cells


def arr(ctype, name, vals, per=12, fmt=lambda v: f"0x{v:04x}"):
    vals = vals or [0]
    lines = [f"const {ctype} {name}[{len(vals)}] = {{"]
    for i in range(0, len(vals), per):
        lines.append("  " + ", ".join(fmt(v) for v in vals[i:i + per]) + ",")
    return "\n".join(lines + ["};"])


def c_array(src, name):
    """the values of `const <type> name[n] = { ... };` in a generated .c file, or None"""
    m = re.search(r"const unsigned (?:short|char) " + name + r"\[\d+\] = \{(.*?)\};", src, re.S)
    return None if m is None else tuple(int(v, 0) for v in m.group(1).replace("\n", " ").split(",") if v.strip())


class Shared:
    """arrays already in program ROM, by type and contents: a card or clear table equal to one of them (stage 1's
    title rows, its clear tables, an earlier stage's) is not emitted again; the entry points at the first one"""
    def __init__(self):
        self.seen, self.hits, self.saved = {}, [], 0

    def add(self, ctype, name, vals):
        if vals is not None:
            self.seen.setdefault((ctype, tuple(vals)), name)

    def arr(self, out, ctype, name, vals, *fmt):
        key = (ctype, tuple(vals or [0]))
        if key in self.seen:
            self.hits.append(f"{name} = {self.seen[key]}")
            self.saved += len(key[1]) * (2 if "short" in ctype else 1)
            return self.seen[key]
        self.seen[key] = name
        out.append(arr(ctype, name, vals, *fmt))
        return name


def main():
    args = sys.argv[1:]
    rom = open(args[0], "rb").read()
    out = args[1]
    opts, cur = {}, None
    for v in args[2:]:
        if v.startswith("--"):
            cur = opts.setdefault(v, [])
        elif cur is not None:
            cur.append(v)
    if SC1_FIRST is None:
        raise SystemExit(f"CPS1_BOARD={BOARD.name}: no scroll1 extension range (the later stages need megaman)")
    title_c = open(os.path.join(out, "title_assets.c")).read()
    th = open(os.path.join(out, "title_assets.h")).read()
    clear.cols = (int(re.search(r"TITLE_COL0 (\d+)", th).group(1)) - 8, int(re.search(r"TITLE_COLS (\d+)", th).group(1)))
    gfx_path = os.path.join(out, "gfx.bin")
    gfx = Tiles.gfx = BOARD.load_gfx(gfx_path)
    report = []
    if "--rom" not in opts:
        raise SystemExit("usage: build_stage_cards.py <ff2 rom> <assets dir> --rom --card <stage>... "
                         "[--clear <stage>]... [--car] [--go] [--rescue]")
    cards = {int(v.split(":", 1)[0]) for v in opts.get("--card", [])}
    clears = {int(v.split(":", 1)[0]) for v in opts.get("--clear", [])}
    import c_cards_rom as cr
    r, mo = cr.load_rom(args[0]), cr.load_moments()
    nxt = int(re.search(r"CLEAR_SC1_END (0x[0-9a-f]+)", open(os.path.join(out, "clear_assets.h")).read()).group(1), 16)
    c = ['#include "cards_assets.h"', '#include "title_assets.h"', '#include "clear_assets.h"']
    entries = []
    shared = Shared()
    clear_c = open(os.path.join(out, "clear_assets.c")).read()
    shared.add("unsigned short", "title_rows", c_array(title_c, "title_rows"))
    shared.add("unsigned short", "clear_rows", c_array(clear_c, "clear_rows"))
    shared.add("unsigned char", "clear_states", c_array(clear_c, "clear_states"))
    for stage in sorted(set(cards) | set(clears)):
        p = f"s{stage}"
        cd = cl = None
        if stage in cards:
            t, cd = card(rom, stage, card_rom(r, stage), nxt, title_c, report)
            nxt = t.write(gfx)
            card_rows = shared.arr(c, "unsigned short", f"{p}_card_rows", cd["rows"])
            c += [arr("unsigned short", f"{p}_card_text", cd["text"]), arr("unsigned short", f"{p}_card_pal", cd["pal"], 8)]
        if stage in clears:
            t, cl = clear(stage, clear_rom(r, stage), nxt, report)
            nxt = t.write(gfx)
            c.append(arr("unsigned short", f"{p}_clear_keys", cl["keys"], 8))
            clear_states = shared.arr(c, "unsigned char", f"{p}_clear_states", cl["states"], 11, str)
            clear_rows = shared.arr(c, "unsigned short", f"{p}_clear_rows", cl["rows"])
            c += [arr("unsigned short", f"{p}_clear_text", cl["text"]), arr("unsigned short", f"{p}_clear_pal", cl["pal"], 8)]
        e = [str(stage)]
        e += ([str(cd["col0"]), str(cd["cols"]), card_rows, f"{p}_card_text", str(cd["text_len"]), str(cd["text_row"]), str(cd["text_col0"]),
               str(cd["text_cols"]), f"{p}_card_pal", str(cd["pals"])] if cd else ["0"] * 10)
        e += ([str(cl["col0"]), str(cl["cols"]), f"{p}_clear_keys", str(len(cl["keys"])), clear_states, clear_rows, f"{p}_clear_text",
               str(cl["text_col0"]), str(cl["text_cols"]), f"{p}_clear_pal", str(cl["pals"])] if cl else
              ["0"] * 11)
        entries.append("  {" + ", ".join(e) + "},")
    car = None
    if "--car" in opts:
        area = int(mo[("car", "area")][0])
        t, car = car_text(rom, (cr.play_vram(r, area), cr.play_cgram(r, bonus=True), f"ff2.sfc (area {area})"), nxt, report)
        nxt = t.write(gfx)
        c += [arr("unsigned short", "car_text_cells", car["cells"]), arr("unsigned short", "car_text_pal", car["pal"], 8),
              arr("unsigned short", "car_text_key", [(s << 8) | (X << 0) for s, X, Y in CAR_TEXT], 8,
                  lambda v: f"0x{v:06x}UL").replace("unsigned short", "unsigned long"),
              arr("unsigned char", "car_text_attr", [Y for s, X, Y in CAR_TEXT], 12, str)]
    rescue = None
    if "--rescue" in opts:
        area = int(mo[("rescue", "area")][0])
        t, rescue = rescue_text((cr.rescue_vram(r, area, 0x24), cr.play_cgram(r), f"ff2.sfc (area {area})"), nxt, report)
        nxt = t.write(gfx)
        c += [arr("unsigned short", "rescue_cells", rescue["cells"]), arr("unsigned short", "rescue_pal", rescue["pal"], 8)]
    go = None
    if "--go" in opts:
        area = int(mo[("go", "area")][0])
        t, go = go_sign(rom, (cr.play_vram(r, area), cr.play_cgram(r), f"ff2.sfc (area {area})"), nxt, report)
        nxt = t.write(gfx)
        c.append(arr("unsigned short", "go_cells", go))
    open(gfx_path, "wb").write(gfx)
    c.append("const StageCard stage_cards[STAGE_CARDS] = {")
    c += entries
    c.append("};")
    h = ["/* Generated by tools/convert/build_stage_cards.py from your own FF2 captures. */",
         "#ifndef CARDS_ASSETS_H", "#define CARDS_ASSETS_H",
         "/* a later stage's title card and stage clear, drawn as stage 1's (title_assets, clear_assets: the",
         " * same states and columns) with scroll1 palettes from CARDS_PAL0 */",
         "typedef struct {",
         "    unsigned char stage;                          /* 1-based */",
         "    short card_col0, card_cols;                   /* scroll1 columns of the picture's patterns */",
         "    const unsigned short *card_rows;              /* TITLE_PATTERNS x card_cols x (code, palette); 0 none */",
         "    const unsigned short *card_text;              /* (letters + 1) x 2 rows x text_cols x (code, palette) */",
         "    short text_len, text_row, text_col0, text_cols;",
         "    const unsigned short *card_pal;               /* 3 x pals x 16: normal, blink A, blink B */",
         "    short card_pals;",
         "    short clear_col0, clear_cols;",
         "    const unsigned short *clear_keys;             /* sorted: $D744 << 8 | $D745 after the frame */",
         "    short clear_nkeys;",
         "    const unsigned char *clear_states;            /* per key: screen rows 2-11 (pattern + 1), HUD rows cut */",
         "    const unsigned short *clear_rows;             /* patterns x clear_cols x (code, palette) */",
         "    const unsigned short *clear_text;             /* 2 rows x clear_text_cols x (code, palette) */",
         "    short clear_text_col0, clear_text_cols;",
         "    const unsigned short *clear_pal;              /* 6 x pals x 16: flag normal, A, B; text red, then cream */",
         "    short clear_pals;",
         "} StageCard;",
         f"#define CARDS_PAL0 {PAL0}",
         f"#define STAGE_CARDS {len(entries)}",
         "extern const StageCard stage_cards[STAGE_CARDS];",
         "/* the bonus stages' messages: per variant (string << 8 | its byte column, attribute) BG3 rows 7-8 as",
         " * scroll1 rows 11-12, columns 8-55 (2 x 48 cells: code, palette from CARDS_PAL0) */",
         f"#define CAR_TEXTS {len(CAR_TEXT) if car else 0}",
         f"#define CAR_TEXT_PALS {car['pals'] if car else 0}",
         "extern const unsigned long car_text_key[];",
         "extern const unsigned char car_text_attr[];",
         "extern const unsigned short car_text_cells[];   /* CAR_TEXTS x 2 x 48 x (code, palette) */",
         "extern const unsigned short car_text_pal[];",
         "/* the GO sign ($82:9AD5): per entry (X / $18: GO, right, down, up arrow, blank) 3 rows x 6 cells x",
         " * (code, palette), drawn from scroll1 row 4 + BG3 row, column 8 + 3 x BG3 column / 2 */",
         "/* area 22's clear text ($82:C718): attribute $24, then $28, BG3 rows 10-11 as scroll1 rows",
         " * RESCUE_ROW..+1, columns 8-55 (2 x 48 cells: code, palette from CARDS_PAL0) */",
         f"#define RESCUE_TEXTS {2 if rescue else 0}",
         f"#define RESCUE_PALS {rescue['pals'] if rescue else 0}",
         f"#define RESCUE_ROW {4 + RESCUE_ROW}",
         "extern const unsigned short rescue_cells[];",
         "extern const unsigned short rescue_pal[];",
         f"#define GO_ENTRIES {GO_ENTRIES if go else 0}",
         "extern const unsigned short go_cells[];",
         f"#define LATER_SC1_END 0x{nxt:04x}",
         "#endif"]
    open(os.path.join(out, "cards_assets.h"), "w").write("\n".join(h) + "\n")
    open(os.path.join(out, "cards_assets.c"), "w").write("\n".join(c) + "\n")
    report.append(f"shared tables (equal contents, not emitted again): {shared.saved} bytes; " + "; ".join(shared.hits))
    report.append(f"scroll1 extension ranges: {BOARD.sc1_ext_index(nxt)} units, the last code "
                  f"0x{BOARD.sc1_ext_code(BOARD.sc1_ext_index(nxt) - 1):04x}")
    open(os.path.join(out, "cards_report.txt"), "w").write("\n".join(report) + "\n")
    print("\n".join(report))


if __name__ == "__main__":
    main()
