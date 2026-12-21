"""The VRAM and CGRAM images the stage cards, the stage clears and the ending's text layer are drawn from, built
from ff2.sfc (the inputs of build_title, build_clear, build_stage_cards and build_ending).

Each function returns a 64 KB VRAM image or a 512-byte CGRAM image holding, at the addresses the converters read,
what FF2's own loads and writes put there (ff2_image's jobs and the routines cited below); bytes no load writes
are 0. The moments drawn (which area, which step, which page of text) are the recorded table
tools/rombuild/recorded/c_moments.tsv (numbers only, read by load_moments); tools/rombuild/c_check_cards.py
compares every image with the matching frames of Mesen captures and dumps.

VRAM addresses are SNES word addresses unless named "byte".
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "rombuild"))
import ff2_image as fi  # noqa: E402
from ff2_unpack import lorom_off  # noqa: E402

MOMENTS = os.path.join(HERE, "..", "rombuild", "recorded", "c_moments.tsv")
BG3_MAP = 0x4C00                 # BG3's tilemap (every .ppu of the cards, clears and play)
CARD_MAP_WORD = 0x4EE0           # $82:C7C2's second job: $7F:E500, $240 bytes (rows 23-31)
NAME_CLEAR = 0x83D7AA            # $82:C59E: $40 zero bytes to $4EA0 and to $4EC0 (the name's rows)
NAME_PAL = 0x82E94C              # $82:C4EE: 8 bytes to CGRAM byte 8 (BG3 palette 1, the name's letters)
CLEAR_TEXT_PAL = 0x83DC78        # $82:C6FC: 8 bytes + ($ADC8 & $10) / 2 to CGRAM byte 8
CLEAR_STRING = 0x82E954          # $82:C725: the clear's text ($82:C9CC, buffer byte 8)
CLEAR_DIGIT_X = 0x1E             # $82:C73E: the stage digit ($82:C9F8) at buffer byte $1E
CLEAR_TEXT_WORD = 0x4D40         # $82:C748: the buffer's two rows ($80 bytes, $82:C991) to BG3 rows 10-11
FLAG_STATES = (0x7FB540, 0x7FB580, 0x7FB5C0)   # $82:C759: count 0-4 (and $0B), 5-6, 7-10


def load_rom(path):
    return fi.load_rom(path)


def load_moments(path=MOMENTS):
    """{(screen, field): [values]} from the recorded table (tab-separated; # comments)."""
    out = {}
    for line in open(path):
        if not line.strip() or line.startswith("#"):
            continue
        f = line.rstrip("\n").split("\t")
        out[(f[0], f[1])] = f[2:]
    return out


def text_index(rom, area):
    """$84:C128[area] & $1F: the area's stage text index ($82:C4F8, $82:C737, $82:C785)."""
    return rom[lorom_off(0x84C128) + area] & 0x1F


def put(img, word, data):
    b = word * 2
    img[b:b + len(data)] = data


def put_words(img, word, words):
    put(img, word, b"".join(bytes((w & 0xFF, w >> 8)) for w in words))


def words_at(img, word, n):
    return [img[(word + i) * 2] | img[(word + i) * 2 + 1] << 8 for i in range(n)]


def screen(rom, kind, area):
    """VRAM after the jobs of a screen kind (ff2_image.SCREENS) for an area, as a bytearray."""
    img, _ = fi.vram_image(rom, fi.SCREENS[kind], area)
    return img


# ---- the stage card ($82:C306 on) --------------------------------------------------------------------

def card_name(rom, tix):
    """$82:C4EE: the name's text $82:(word $82:E8DA + 4 tix) (a length byte, then the letters) and its
    first VRAM word $82:E8DC + 4 tix."""
    o = lorom_off(0x82E8DA + 4 * tix)
    ptr, word = rom[o] | rom[o + 1] << 8, rom[o + 2] | rom[o + 3] << 8
    t = lorom_off(0x820000 | ptr)
    return bytes(rom[t + 1:t + 1 + rom[t]]), word


def name_words(rom, img, tix):
    """The name's rows as $82:C59E clears them ($83:D7AA, $40 bytes each to $4EA0 and $4EC0) and $82:C525
    types them whole: letter c at word + i is $24:(c + $60), the word below ($20 on) $24:((c + $60) | $40)."""
    put(img, 0x4EA0, fi.raw(rom, NAME_CLEAR, 0x40))
    put(img, 0x4EC0, fi.raw(rom, NAME_CLEAR, 0x40))
    text, word = card_name(rom, tix)
    for i, c in enumerate(text):
        w = 0x2400 | ((c + 0x60) & 0xFF)
        put_words(img, word + i, [w])
        put_words(img, word + i + 0x20, [w | 0x40])


def card_vram(rom, area, kind="stage card"):
    """A stage card with its picture up and the name typed whole: the screen kind's jobs (card + card_lower
    over the area's), the card's map rows ($82:C7C2: $7F:E500 -> $4EE0) and the name."""
    img = screen(rom, kind, area)
    put(img, CARD_MAP_WORD, fi.window_7f(rom, 0x7FE500, 0x240))
    name_words(rom, img, text_index(rom, area))
    return bytes(img)


def flag_source(tix, state):
    """$82:C759: the card's palette state (0 count 0-4: $7F:B540, also the count-$0B reset, which adds no
    stage offset; 1 count 5-6: $7F:B580; 2 count 7-10: $7F:B5C0; 1 and 2 plus 128 tix, $82:C780)."""
    return FLAG_STATES[state] + (128 * tix if state else 0)


def card_cgram(rom, area, state):
    """CGRAM bytes 0-63 of a card in a blink state: $82:C798 copies 8 bytes of the state to palette 0 and
    its bytes 16-63 to palettes 2-7; palette 1 is the name's ($82:C4EE: $82:E94C)."""
    st = fi.window_7f(rom, flag_source(text_index(rom, area), state), 64)
    return st[:8] + fi.raw(rom, NAME_PAL, 8) + st[16:64] + bytes(448)


# ---- the stage clear ($82:C5D4, $82:C604) ---------------------------------------------------------------

def clear_calls():
    """$82:C604's table writes, call by call from $82:C5D4 (table $D74C from $82:C81D: lines 16-91 at $2F):
    [(step $D744, word $D745, the 76 values of lines 16-91)] after each call, up to the first call of step
    $0A. Step 0 ($82:C61B) sets the word to 0 and runs on into step 2; step 2 ($82:C62C): word + 4, below $40
    the first $40 - word values = word - $11, at $40 step 4 (no write); step 4 ($82:C664: the card's jobs,
    $7F:D000 -> $4800, palettes $7F:B540) sets the word to 0 and runs on into step 6 ($82:C6A7): word + 4, at
    $4A or more step 8, then the first `word` values = $E9 - word; step 8 ($82:C6D7) runs on into step $0A
    ($82:C6E6: the blink, the text; the table stays)."""
    v = [0x2F] * 76
    out = []
    step, n = 0, 0
    while True:
        if step == 0:
            n, step = 0, 2
        if step == 2:
            n += 4
            if n >= 0x40:
                step = 4
            else:
                for k in range(0x40 - n):
                    v[k] = (n - 0x11) & 0xFFFF
            out.append((step, n, list(v)))
            continue
        if step == 4:
            n, step = 0, 6
        if step == 6:
            n += 4
            if n >= 0x4A:
                step = 8
            for k in range(n):
                v[k] = (0xE9 - n) & 0xFFFF
            out.append((step, n, list(v)))
            continue
        out.append((0x0A, 1, list(v)))          # step 8 -> $0A, the blink count ($D745) 1
        return out


def text_words(rom, s, X, Y, buf=None):
    """$82:C9CC: string $82:s (0-ended) into the buffer $7E:233E (2 rows of 32 words) from byte X, attribute
    Y >> 1 ($D865): a letter c is the 2 x 2 characters ($D865:$82:E937[c]) << 1 (+1, +$10, +$11), 4 bytes
    on; a space 2 bytes on."""
    buf = [0] * 64 if buf is None else buf
    o = lorom_off(0x820000 | s)
    while rom[o]:
        ch = rom[o]
        if ch != 0x20:
            w = ((((Y >> 1) << 8) | rom[lorom_off(0x82E937) + ch]) << 1) & 0xFFFF
            c = X // 2
            buf[c], buf[c + 1], buf[32 + c], buf[32 + c + 1] = w, w + 1, w + 0x10, w + 0x11
            X += 4
        else:
            X += 2
        o += 1
    return buf


def digit_words(rom, buf, digit, X, Y):
    """$82:C9F8: digit (& $0F) as $82:E967[digit] through $82:CA12, at buffer byte X, attribute Y >> 1."""
    w = ((((Y >> 1) << 8) | rom[lorom_off(0x82E967) + (digit & 0x0F)]) << 1) & 0xFFFF
    c = X // 2
    buf[c], buf[c + 1], buf[32 + c], buf[32 + c + 1] = w, w + 1, w + 0x10, w + 0x11
    return buf


def clear_text(rom, area, Y=0x24):
    """The clear's text buffer: $82:C9B8 clears it, $82:C725 writes $82:E954 at byte 8 and the stage digit
    (text index + 1) at byte $1E with attribute Y ($24 from $82:C6FC; $82:C718, area 22's, picks $24 or $28
    by $ADC8 bit 4)."""
    buf = text_words(rom, CLEAR_STRING & 0xFFFF, 8, Y)
    return digit_words(rom, buf, text_index(rom, area) + 1, CLEAR_DIGIT_X, Y)


def clear_vram(rom, area):
    """A stage clear at step $0A: the screen kind "stage clear" (bg3_font, bg3_d000, card over the area's),
    the card's map rows and the text in BG3 rows 10-11 ($82:C991 to $4D40)."""
    img = screen(rom, "stage clear", area)
    put(img, CARD_MAP_WORD, fi.window_7f(rom, 0x7FE500, 0x240))
    put_words(img, CLEAR_TEXT_WORD, clear_text(rom, area))
    return bytes(img)


def clear_cgram(rom, area, state, text):
    """CGRAM bytes 0-63 of a clear in a blink state (as the card's) with the text colour text (0 or 1:
    $82:C6FC, $83:DC78 + 8 x ($ADC8 bit 4))."""
    st = fi.window_7f(rom, flag_source(text_index(rom, area), state), 64)
    return st[:8] + fi.raw(rom, CLEAR_TEXT_PAL + 8 * text, 8) + st[16:64] + bytes(448)


# ---- play screens: the bonus stages' messages, the GO sign, area 22's clear text --------------------------

def play_vram(rom, area):
    """A play screen's VRAM (the screen kind "play", or "play, stage 1 (licence at $4800)" in area 0-2)."""
    return screen(rom, "play, stage 1 (licence at $4800)" if area <= 2 else "play", area)


def play_cgram(rom, bonus=False):
    """CGRAM bytes 0-63 of play: the HUD palettes ($82:C2E4), in a bonus stage $82:C2F5's 8 bytes at $30."""
    img, _ = fi.cgram_image(rom, ("hud", "bonus") if bonus else ("hud",))
    return bytes(img)


def rescue_vram(rom, area, Y):
    """Area 22's clear text in BG3 rows 10-11: $82:C718 with attribute Y ($24 or $28), over play."""
    img = bytearray(play_vram(rom, area))
    put_words(img, CLEAR_TEXT_WORD, clear_text(rom, area, Y))
    return bytes(img)


# ---- the ending's text layer (scene $21, area 33) -------------------------------------------------------

def ending_bank_7f(rom, prev_area):
    """Bank $7F when $80:C26F's $80:A674 runs: the last play area's graphics ($80:A56F: 32 zero bytes, the
    packs from $7F:0020), its map over them ($80:A5F7 at $7F:0000), and the scene font block over that."""
    b = bytearray(0x10000)
    g, m, sf = fi.area_gfx(rom, prev_area), fi.area_map(rom, prev_area), fi.scene_font_block(rom)
    b[:len(g)] = g
    b[:len(m)] = m
    b[:len(sf)] = sf
    return b


def typed_page(rom, at, word):
    """$80:C5B0 / $80:C5FF: the page of text $83:at typed to its end, at BG3 word `word`: a character c
    (below $80) is $30c - $20 over $30c + $20 (two rows), the next column; a byte with bit 7 the next line
    (2 rows on); $FF or $FE ends the page. -> {word: tile word}"""
    out = {}
    o = lorom_off(0x830000 | at)
    line = col = 0
    while rom[o] not in (0xFF, 0xFE):
        c = rom[o]
        o += 1
        if c & 0x80:
            line, col = line + 1, 0
            continue
        t = (0x3000 | c) - 0x20
        a = word + 64 * line + col
        out[a], out[a + 0x20] = t, t + 0x40
        col += 1
    return out


def map_page(rom, area, x, y):
    """$80:910B: the 32 x 32-word page the page table gives region (y >> 8, x >> 8) (bank $7F = the area's
    map, as loaded), or $400 zero words for $FFFF."""
    p = fi.page_table(rom, area)[(y >> 8) * 32 + (x >> 8)]
    if p == 0xFFFF:
        return bytes(0x800)
    m = fi.area_map(rom, area)
    if p + 0x800 > len(m):
        raise SystemExit(f"area {area}: page ${p:04X} lies past the map (bank $7F there is not modelled)")
    return bytes(m[p:p + 0x800])


def ending_vram(rom, mo):
    """The ending's VRAM in scene $21 with its page typed whole (c_moments.tsv "ending"):
    words $2000-$3FFF: $80:A674's DMA of bank $7F ($4000 bytes: the scene font, then the last play area's map
      and graphics as ending_bank_7f), $80:A6BC's $7F:D000 at $3900;
    words $4000-$4BFF: bg3_font and bg3_d000 as the last play area left them;
    $4C00-$4FFF: $80:8FE4's zeros, $80:B267's $2000 fill ($80:C58D's page_start), the page typed;
    $5000-$5FFF: $80:8FE4's zeros, then $80:90B1 (BG1 at $5000 from camera x 0) and $80:90DE (BG2 at $5800 from
      camera x $100: the page into the second half, $80:910B) of the scene's area."""
    prev, area = int(mo[("ending", "prev_area")][0]), int(mo[("ending", "scene_area")][0])
    at, word = (int(v, 16) for v in mo[("ending", "page")][:2])
    img = bytearray(0x10000)
    put(img, 0x2000, ending_bank_7f(rom, prev)[:0x4000])
    put(img, 0x3900, fi.vram_job(rom, "bg3_d000_3900")[1])
    put(img, 0x4000, fi.bg3_font(rom))
    put(img, 0x4800, fi.vram_job(rom, "bg3_d000")[1])
    put_words(img, BG3_MAP, [0x2000] * 0x400)
    for a, w in typed_page(rom, at, word).items():
        put_words(img, a, [w])
    for base, (x, y) in ((0x5000, (0, 0)), (0x5800, (0x100, 0))):
        put(img, base | (0x400 if x & 0x100 else 0), map_page(rom, area, x, y))
    return bytes(img)


def ending_cgram(rom):
    """CGRAM bytes 0-63 in the ending: the HUD palettes ($82:C2E4, from play), $80:AA99's 32 bytes $82:E4EA at
    byte $20 (palettes 4-7)."""
    img, _ = fi.cgram_image(rom, ("hud", "title_text"))
    return bytes(img)
