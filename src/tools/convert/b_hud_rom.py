"""The HUD builders' inputs from ff2.sfc (build_hud, build_hud3, build_car_hud, build_hud_bar0, build_hud_own2,
build_hud_faces, build_hud_extra).

The HUD builders turn BG3 characters (VRAM word $4000, 2bpp), the HUD palettes (CGRAM bytes $00-$3F) and the
portraits ($7F:D800 + 64 id) into CPS-1 tiles. They get these arrays from the ROM image layer
(tools/rombuild/ff2_image.py), as SNES VRAM, CGRAM and work-RAM images at the addresses FF2 loads them to:

  VRAM        the bg3_font job ($80:A6E7: $7F:C000, $1000 bytes -> VRAM word $4000, characters 0-255) and the
              portrait slots ($82:CB2A: portrait id -> VRAM $4080 + 32 slot, characters $10 + 4 slot) filled
              as the recorded table says (b_hud_slots.tsv: which id each slot held at the HUD moment);
  CGRAM       $82:C2E4's HUD palettes ($83:DC70, 64 bytes -> CGRAM byte $00);
  work RAM    bank $7F after the boot unpacks ($80:A533, $80:A551): the portraits at $7F:D800;
  characters  per FF2 character c the name record $82:EA3F[c] ($82:CBD3): byte 0 the portrait id, bytes 8-11
              the BG3 characters of the name FF2 writes into HUD row 0.

Bytes no ROM load puts there are unknown: reading one raises (Known), so a run proves it read only
ROM-derived bytes. The CGRAM image is plain bytes (snes_ppu.palette converts all 256 colours; the builders
use palettes 0-7 only).

Recorded table (tools/rombuild/recorded/b_hud_slots.tsv, checked by tools/rombuild/b_check_hud.py):

    slot  <slot 0-3>  <portrait id>

fields tab-separated, decimal; lines starting with # are comments.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "rombuild"))
import ff2_image as fi  # noqa: E402

SLOT_BYTE = 0x8100            # VRAM word $4080 (portrait slot 0), bytes
NAME_RECORDS = 0x82EA3F       # $82:CBD3: word per character -> its name record (bank $82)
DEFAULT_SLOTS = os.path.join(ROOT, "tools", "rombuild", "recorded", "b_hud_slots.tsv")


class Known:
    """A byte image with a mask: indexing or slicing a byte the loads did not write raises."""

    def __init__(self, data, mask, name):
        self.data, self.mask, self.name = bytes(data), bytes(mask), name

    def __len__(self):
        return len(self.data)

    def __getitem__(self, k):
        if isinstance(k, slice):
            r = range(*k.indices(len(self.data)))
            bad = [i for i in r if not self.mask[i]]
            if bad:
                raise SystemExit(f"{self.name}: read of bytes no ROM load writes (0x{bad[0]:x})")
            return self.data[k]
        if not self.mask[k]:
            raise SystemExit(f"{self.name}: read of byte 0x{k:x}, which no ROM load writes")
        return self.data[k]


def load_slots(path):
    """{slot: portrait id} from the recorded table"""
    out = {}
    for line in open(path):
        if not line.strip() or line.startswith("#"):
            continue
        f = line.rstrip("\n").split("\t")
        if f[0] != "slot" or len(f) != 3:
            raise SystemExit(f"{path}: bad row {line!r}")
        out[int(f[1])] = int(f[2])
    return out


def rom_args(argv):
    """the builders' command line: --rom <ff2 rom> [--slots <table>] <rest...> -> (rom path, slots path, rest)"""
    args = list(argv)
    i = args.index("--rom")
    rom_path = args[i + 1]
    del args[i:i + 2]
    slots = None
    if "--slots" in args:
        i = args.index("--slots")
        slots = args[i + 1]
        del args[i:i + 2]
    return rom_path, slots, args


def hud_vram(rom, slots=None):
    """VRAM with bg3_font at word $4000 and the portrait slots {slot: id} filled (Known, 64 KB). In play the
    four slots hold portraits $82:CB2A wrote, not bg3_font's characters $10-$1F: a slot not given is unknown."""
    img, mask = fi.vram_image(rom, ("bg3_font",))
    mask[SLOT_BYTE:SLOT_BYTE + 256] = bytes(256)
    for s, pid in (slots or {}).items():
        b = SLOT_BYTE + 64 * s
        img[b:b + 64] = fi.portrait(rom, pid)
        mask[b:b + 64] = b"\1" * 64
    return Known(img, mask, "VRAM")


def hud_cgram(rom):
    """CGRAM with the HUD palettes at byte $00 (512 bytes; the rest 0)."""
    img, _ = fi.cgram_image(rom, loads=("hud",))
    return bytes(img)


def boot_wram(rom):
    """Work RAM $7E:0000-$7F:FFFF with bank $7F as the boot unpacks leave it (Known, 128 KB)."""
    bank, mask = fi.bank_7f_boot(rom)
    return Known(bytes(0x10000) + bytes(bank), bytes(0x10000) + bytes(mask), "work RAM")


def name_record(rom, c):
    """FF2 character c's name record ($82:EA3F[c]): 12 bytes (portrait id, attribute, 10 characters)."""
    p = fi.raw(rom, NAME_RECORDS + 2 * c, 2)
    return fi.raw(rom, 0x820000 | p[0] | p[1] << 8, 12)


def char_tiles(rom, c):
    """(the 4 BG3 characters of c's name in HUD row 0 ($82:CBD3: record bytes 8-11), its portrait id)"""
    r = name_record(rom, c)
    return list(r[8:12]), r[0]
