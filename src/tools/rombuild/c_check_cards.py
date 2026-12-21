"""Check group C's ROM inputs (tools/convert/c_cards_rom.py and tools/rombuild/recorded/c_moments.tsv) against the
recordings the capture mode reads (development tool; reads captures, not shipped).

usage: python3 -I tools/rombuild/c_check_cards.py <ff2.sfc> [--root <dir holding captures/ and out/>]

For every converter input of build_title, build_clear, build_stage_cards and build_ending as tools/build/
build_assets.sh passes it, the capture mode's input (the frames each converter picks from its capture) and the ROM
mode's are compared on what the converter reads from them:
  pictures   BG3 rows 23-31 drawn (build_title.bg3_rows: palette, colour per pixel)
  names      the card's name rows drawn, on the name's columns
  texts      the clear's text rows 10-11 drawn
  states     the clear's table states (key -> picture, table) from the frames, and the card's (title_frames)
  palettes   CGRAM bytes 0-63 (BG3's palettes) of each blink state / screen
  car, go    the bonus messages' and the GO sign's words drawn with the screen's characters
  rescue     area 22's clear text words (palette bits as the converter rewrites them) and their drawing
  ending     VRAM bytes $4000-$BFFF (the two character bases build_ending converts) and CGRAM bytes 0-63
  moments    c_moments.tsv's areas against $ADC6 of the dumps' work RAM
One line per check: ok / DIFF, what, where. Exit status 1 if any differs.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "convert"))
import c_cards_rom as cr  # noqa: E402
import build_title as bt  # noqa: E402
import build_clear as bc  # noqa: E402
import build_stage_cards as bs  # noqa: E402

V = "out/pres/boot1/video"
PR = "out/m3b_pres"
CARDS = {2: PR + "/card2", 3: PR + "/card3", 4: PR + "/clear3card4", 5: PR + "/card5", 6: PR + "/clear5card6"}
CLEARS = {2: PR + "/clear2", 3: PR + "/clear3card4", 4: PR + "/clear4", 5: PR + "/clear5card6"}
CAR = "captures/stages_2p/seg10/dumps/a06_play_f146076"
GO = "captures/stage1_full/f06984"
RESCUE = "captures/stages_2p/seg50/dumps/a22_start_f305634"
ENDING = "captures/stages_2p/seg50/dumps/a33_play_f306565"
PREV = "captures/stages_2p/seg50/dumps/a22_win0_0_f305796"

bad = []


def check(ok, what, where):
    print(f"{'ok  ' if ok else 'DIFF'}\t{what}\t{where}")
    if not ok:
        bad.append(what)


def picture(v):
    return bt.bg3_rows(v, bt.MAP_ROW, bt.MAP_LINES // 8)


def name_px(rom, v, area):
    text, word = cr.card_name(rom, cr.text_index(rom, area))
    row, col = (word - bt.MAP_WORD) >> 5, word & 31
    return [r[col * 8:(col + len(text)) * 8] for r in bt.bg3_rows(v, row, 2)]


def states(calls):
    frames, prev = [], None
    for call in calls:
        if call is None:
            prev = None
            continue
        step, word, v = call
        if v != prev or step >= 8:
            frames.append(((step << 8) | (word & 0xFF if step < 8 else 0), 1 if step >= 8 else 0, v))
        prev = v
    out = {}
    for key, pic, v in frames:
        out.setdefault(key, (pic, v))
    return out


def text_rows(v):
    return bt.bg3_rows(v, bc.TEXT_ROW, 2)


def main():
    args = sys.argv[1:]
    if "--root" in args:
        os.chdir(args[args.index("--root") + 1])
    rom = cr.load_rom(args[0])
    raw = open(args[0], "rb").read()
    mo = cr.load_moments()

    # build_title: stage 1's card (boot1 f01236, blink states f01000 normal, f01092 A, f01072 B)
    v = open(V + "/f01236.vram", "rb").read()
    rv, rcg = bt.rom_inputs(args[0])
    check(picture(v) == picture(rv), "title picture", V + "/f01236")
    check(name_px(rom, v, 0) == name_px(rom, rv, 0), "title name", V + "/f01236")
    for k, f in enumerate(("f01000", "f01092", "f01072")):
        check(open(f"{V}/{f}.cgram", "rb").read()[:64] == rcg[k][:64], f"title palettes, state {k}", f"{V}/{f}")

    # build_clear: stage 1's clear (out/pres/clear)
    calls, vrams, vt, cgs, src = bc.capture_inputs("out/pres/clear")
    rcalls, rvrams, rvt, rcgs, _ = bc.rom_inputs(args[0])
    check(states(calls) == states(rcalls), "clear 1 table states ($82:C604 port)", "out/pres/clear")
    for f, a, b in zip((bc.PIC_PLAIN, bc.PIC_TEXT), vrams, rvrams):
        check(picture(a) == picture(b), "clear 1 picture", f"f{f}")
    check(text_rows(vt) == text_rows(rvt), "clear 1 text", f"f{bc.PIC_TEXT}")
    for k in range(6):
        check(cgs[k][:64] == rcgs[k][:64], f"clear 1 palettes, state {k}", src)

    # build_stage_cards
    for stage, cap in CARDS.items():
        v, cg, src = bs.card_capture(stage, cap)
        rv, rcg, _ = bs.card_rom(raw, stage)
        area = bs.STAGE_AREA[stage]
        check(picture(v) == picture(rv), f"stage {stage} card picture", f"{cap}: {src}")
        check(name_px(rom, v, area) == name_px(rom, rv, area), f"stage {stage} card name", cap)
        for k in range(3):
            check(cg[k][:64] == rcg[k][:64], f"stage {stage} card palettes, state {k}", cap)
    for stage, cap in CLEARS.items():
        calls, vrams, vt, cgs, psrc, csrc = bs.clear_capture(stage, cap)
        rcalls, rvrams, rvt, rcgs, _, _ = bs.clear_rom(raw, stage)
        check(states(calls) == states(rcalls), f"stage {stage} clear table states", cap)
        for n, (a, b) in enumerate(zip(vrams, rvrams)):
            check(picture(a) == picture(b), f"stage {stage} clear picture {n} ({('step 6', 'step $0A')[n]})", f"{cap}: {psrc}")
        check(text_rows(vt) == text_rows(rvt), f"stage {stage} clear text", f"{cap}: {psrc}")
        for k in range(6):
            check(cgs[k][:64] == rcgs[k][:64], f"stage {stage} clear palettes, state {k}", f"{cap}: {csrc}")

    def words_px(vram, s, X, Y):
        return bs.words_pixels(vram, bs.text_words(raw, s, X, Y), 2)

    area = int(mo[("car", "area")][0])
    v, cg, _ = bs.dump_inputs(CAR)
    rv, rcg = cr.play_vram(rom, area), cr.play_cgram(rom, bonus=True)
    check(all(words_px(v, *e) == words_px(rv, *e) for e in bs.CAR_TEXT), "bonus messages drawn", CAR)
    check(cg[:64] == rcg[:64], "bonus messages palettes", CAR)

    area = int(mo[("go", "area")][0])
    v, _, _ = bs.dump_inputs(GO)
    rv = cr.play_vram(rom, area)
    ok = True
    for e in range(bs.GO_ENTRIES):
        o = bs.lorom(0x82, bs.GO_TABLE + e * 0x18)
        buf = [0] * 96
        for r in range(3):
            for c in range(4):
                buf[r * 32 + c] = raw[o + r * 8 + c * 2] | raw[o + r * 8 + c * 2 + 1] << 8
        ok &= bs.words_pixels(v, buf, 3) == bs.words_pixels(rv, buf, 3)
    check(ok, "GO sign drawn", GO)

    area = int(mo[("rescue", "area")][0])
    v, cg, _ = bs.dump_inputs(RESCUE)
    rv, rcg = cr.rescue_vram(rom, area, 0x24), cr.play_cgram(rom)

    def rescue_bufs(vram):
        buf = cr.words_at(vram, cr.CLEAR_TEXT_WORD, 64)
        return [[(w & ~0x1C00) | ((y >> 2) & 7) << 10 if w else 0 for w in buf] for y in (0x24, 0x28)]
    check(rescue_bufs(v) == rescue_bufs(rv), "area 22 clear text words", RESCUE)
    check(all(bs.words_pixels(v, b, 2) == bs.words_pixels(rv, b, 2) for b in rescue_bufs(rv)), "area 22 clear text drawn",
          RESCUE)
    check(cg[:64] == rcg[:64], "area 22 clear text palettes", RESCUE)

    # build_ending
    v = open(ENDING + ".vram", "rb").read()
    rv = cr.ending_vram(rom, mo)
    d = [i for i in range(0x4000, 0xC000) if v[i] != rv[i]]
    check(not d, "ending VRAM bytes $4000-$BFFF", ENDING + (f": {len(d)} differ from ${d[0]:04X}" if d else ""))
    check(open(ENDING + ".cgram", "rb").read()[:64] == cr.ending_cgram(rom)[:64], "ending palettes", ENDING)

    # c_moments.tsv's areas against $ADC6
    def adc6(base):
        return open(base + ".wram", "rb").read()[0xADC6]
    for (scr, field), base in ((("ending", "scene_area"), ENDING), (("ending", "prev_area"), PREV),
                               (("car", "area"), CAR), (("rescue", "area"), RESCUE)):
        got = adc6(base)
        check(got == int(mo[(scr, field)][0]), f"c_moments {scr} {field} = {mo[(scr, field)][0]}", f"{base}: $ADC6 {got}")
    print(f"{'all ok' if not bad else str(len(bad)) + ' differ'}")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
