"""Check the HUD builders' ROM-mode inputs (tools/convert/b_hud_rom.py) and the recorded portrait slots
(tools/rombuild/recorded/b_hud_slots.tsv) against the dumps the capture mode reads (development tool; reads
captures, not shipped).

usage: python3 -I b_check_hud.py <ff2.sfc> [--root <dir holding captures/>] [--slots <table>]

Each line: what, bytes compared, bytes equal. Exit status 1 when any comparison differs.
  - the table: each slot's portrait (ff2_image.portrait) against stage1_full f03400's VRAM $4080 + 32 slot;
    and each id against the record FF2 took it from (players' name records $82:EA3F[chr] byte 0 for the
    characters of hud_template.c's HUD_SHOWN, object panel 0's record $82:EA87 byte 0);
  - the VRAM image of ROM mode (bg3_font at word $4000, the slots of the table) against f03400's BG3
    characters 0-255 ($8000-$8FFF), every known byte; against a06 f146076 (build_car_hud's dump) the same
    without slots;
  - the HUD palettes ($83:DC70) against f03400's CGRAM $00-$3F;
  - the portraits ($7F:D800-$DFFF of the boot block) against W0's work RAM (rec2 objects60 s2p_502);
  - per FF2 character c (build_assets.sh's --char dumps: 1 sel_haggar, 0 sel_carlos, 2 sel_maki, player
    slot 1): the name record's tiles against the dump's HUD row 0 words 1-4, its portrait id's portrait
    against VRAM $4080, and the dump's BG3 characters 0-255 outside the slots against bg3_font.
"""
import glob
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "convert"))
import b_hud_rom as hr  # noqa: E402

fi = hr.fi
HUD_SHOWN_CHR = (1, 0)        # hud_template.c: player 1 Haggar, player 2 Maki
PANEL0_RECORD = 0x82EA87      # hud_template.c: object panel 0 (BULL)
CHARS = {1: "captures/sel_haggar/video/f01400", 0: "captures/sel_carlos/video/f01400",
         2: "captures/sel_maki/video/f01400"}
HUD = "captures/stage1_full/f03400"
CAR = "captures/stages_2p/seg10/dumps/a06_play_f146076"


def main():
    args = sys.argv[1:]
    root, slots_path = ROOT, hr.DEFAULT_SLOTS
    if "--root" in args:
        i = args.index("--root")
        root = args[i + 1]
        del args[i:i + 2]
    if "--slots" in args:
        i = args.index("--slots")
        slots_path = args[i + 1]
        del args[i:i + 2]
    rom = fi.load_rom(args[0])
    bad = 0

    def report(what, a, b, mask=None):
        nonlocal bad
        idx = [i for i in range(len(a)) if mask is None or mask[i]]
        eq = sum(1 for i in idx if a[i] == b[i])
        if eq != len(idx):
            bad += 1
        print(f"{what}\t{len(idx)}\t{eq}" + ("" if eq == len(idx) else "\tDIFFERS"))

    def rd(base, ext):
        return open(os.path.join(root, base + ext), "rb").read()

    slots = hr.load_slots(slots_path)
    vram = rd(HUD, ".vram")
    for s, pid in sorted(slots.items()):
        b = hr.SLOT_BYTE + 64 * s
        report(f"table: slot {s} = portrait {pid} vs f03400 VRAM ${0x4080 + 32 * s:04X}", fi.portrait(rom, pid),
               vram[b:b + 64])
    want = {s: hr.name_record(rom, c)[0] for s, c in enumerate(HUD_SHOWN_CHR)}
    want[2] = fi.raw(rom, PANEL0_RECORD, 1)[0]
    for s, pid in sorted(want.items()):
        ok = slots.get(s) == pid
        bad += not ok
        print(f"table: slot {s} vs its record's portrait id {pid}\t1\t{int(ok)}" + ("" if ok else "\tDIFFERS"))

    img = hr.hud_vram(rom, slots)
    report("ROM VRAM (bg3_font + slots) vs f03400 $8000-$8FFF", img.data[0x8000:0x9000], vram[0x8000:0x9000],
           img.mask[0x8000:0x9000])
    font = hr.hud_vram(rom)
    car = rd(CAR, ".vram")
    report("ROM VRAM (bg3_font) vs a06 f146076 $8000-$8FFF", font.data[0x8000:0x9000], car[0x8000:0x9000],
           font.mask[0x8000:0x9000])
    report("HUD palettes $83:DC70 vs f03400 CGRAM $00-$3F", fi.hud_palettes(rom), rd(HUD, ".cgram")[:64])
    w0 = sorted(glob.glob(os.path.join(root, "captures/rec2/objects60/s2p_502/wram_*.bin")))[0]
    report("portraits $7F:D800 vs W0 work RAM $7F:D800-$DFFF", b"".join(fi.portraits(rom)),
           open(w0, "rb").read()[0x1D800:0x1E000])
    for c, base in sorted(CHARS.items()):
        v = rd(base, ".vram")
        names, pid = hr.char_tiles(rom, c)
        row0 = [(v[(0x4C00 + 1 + k) * 2] | v[(0x4C00 + 1 + k) * 2 + 1] << 8) & 0x3FF for k in range(4)]
        ok = names == row0
        bad += not ok
        print(f"character {c}: name record tiles {names} vs {base} row 0 words 1-4 {row0}\t4\t{4 if ok else 0}"
              + ("" if ok else "\tDIFFERS"))
        report(f"character {c}: portrait {pid} vs {base} VRAM $4080", fi.portrait(rom, pid),
               v[hr.SLOT_BYTE:hr.SLOT_BYTE + 64])
        report(f"character {c}: bg3_font vs {base} $8000-$8FFF outside the slots", font.data[0x8000:0x9000],
               v[0x8000:0x9000], font.mask[0x8000:0x9000])
    print("all equal" if not bad else f"{bad} comparisons differ")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
