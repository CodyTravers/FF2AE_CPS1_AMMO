"""Pack a program binary + graphics region into a MAME CPS-1 ROM set of the chosen board.

usage: python3 -I pack_cps1.py <set> <program.bin> <gfx.bin> <z80 64K> <oki dir: sf2_18.11c, sf2_19.12c> <out dir>

<set>: ffightae (S224B, 2 MB graphics) or megaman (RCM63B, 8 MB graphics); file names and
layouts from MAME 0.264 cps1.cpp ROM_START( ffightae ) / ROM_START( megaman ):
- program: ROM_LOAD16_WORD_SWAP, 512 KB files (2 on ffightae, 3 on megaman), padded with 0xFF;
- graphics: ROM_LOAD64_WORD, per 2 MB bank four 512 KB files at offsets 0, 2, 4, 6;
- Z80 (64 KB) and the two OKI halves (128 KB each), renamed;
- PLDs copied from the MAME zip in ~/MAME (ffight.zip has no s224bn.1a: s224b.1a stands in,
  MAME only checks its checksum; megaman.zip holds all of megaman's). CPS1_PLDS (environment) names
  another zip to take them from; CPS1_PLDS empty writes no PLDs.
The graphics region may differ from the set's size: a smaller one is padded with 0xFF (the
profiles share the first 2 MB, tools/convert/cps1_board.py), a larger one is cut only when
everything past the set's size is 0xFF (no tile there).
"""
import os
import sys
import zipfile

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "convert"))
from cps1_gfx import split_rom64, word_swap  # noqa: E402

SETS = {
    "ffightae": {
        "zip": "ffight.zip",
        "program": ("ff-23m.8h", "ff-22m.7h"),
        "gfx": (("ff-5m.7a", "ff-7m.9a", "ff-1m.3a", "ff-3m.5a"),),
        "z80": "ff_09.12b", "oki": ("ff_18.11c", "ff_19.12c"),
        "plds": {"buf1": "buf1", "ioa1": "ioa1", "prg1": "prg1", "rom1": "rom1", "sou1": "sou1",
                 "iob1.11e": "iob1.11e", "s224bn.1a": "s224b.1a"},
    },
    "megaman": {
        "zip": "megaman.zip",
        "program": ("rcmu_23b.8f", "rcmu_22b.7f", "rcmu_21a.6f"),
        "gfx": (("rcm_01.3a", "rcm_02.4a", "rcm_03.5a", "rcm_04.6a"),
                ("rcm_05.7a", "rcm_06.8a", "rcm_07.9a", "rcm_08.10a"),
                ("rcm_10.3c", "rcm_11.4c", "rcm_12.5c", "rcm_13.6c"),
                ("rcm_14.7c", "rcm_15.8c", "rcm_16.9c", "rcm_17.10c")),
        "z80": "rcm_09.11a", "oki": ("rcm_18.11c", "rcm_19.12c"),
        "plds": {n: n for n in ("buf1", "ioa1", "prg1", "rom1", "sou1", "rcm63b.1a", "iob1.12d", "bprg1.11d",
                                "ioc1.ic7", "c632.ic1")},
    },
}
PROG_FILE, BANK = 0x80000, 0x200000


def rom_sums(p):
    """The test menu's memory check (game/sandbox/test_mode.inc): its last 16 bytes (free: 0xFF) take
    'TMSM', the ROM count and each 512 KB ROM's 16-bit word sum (the last ROM's up to the table)."""
    n, t = len(p) // PROG_FILE, len(p) - 16
    if p[t:] != b"\xff" * 16:
        return p
    sums = []
    for k in range(n):
        q = p[k * PROG_FILE:min((k + 1) * PROG_FILE, t)]
        sums.append(sum(int.from_bytes(q[i:i + 2], "big") for i in range(0, len(q), 2)) & 0xFFFF)
    tab = b"TMSM" + n.to_bytes(2, "big") + b"".join(v.to_bytes(2, "big") for v in sums)
    return p[:t] + tab + b"\xff" * (16 - len(tab))


def pack(name, prog, gfx, z80, oki, out):
    s = SETS[name]
    os.makedirs(out, exist_ok=True)
    p = open(prog, "rb").read()
    size = PROG_FILE * len(s["program"])
    if len(p) > size:
        sys.exit(f"program too big for {name}: {len(p)} bytes of {size}")
    p = rom_sums(p + b"\xff" * (size - len(p)))
    p = word_swap(p)
    for i, n in enumerate(s["program"]):
        open(os.path.join(out, n), "wb").write(p[i * PROG_FILE:(i + 1) * PROG_FILE])
    g = open(gfx, "rb").read()
    gsize = BANK * len(s["gfx"])
    if len(g) > gsize:
        if g[gsize:].count(0xFF) != len(g) - gsize:
            sys.exit(f"{gfx}: tiles past {gsize:#x} bytes, which {name} cannot hold")
        g = g[:gsize]
    g += b"\xff" * (gsize - len(g))
    for b, names in enumerate(s["gfx"]):
        for n, data in zip(names, split_rom64(g[b * BANK:(b + 1) * BANK])):
            open(os.path.join(out, n), "wb").write(data)
    open(os.path.join(out, s["z80"]), "wb").write(open(z80, "rb").read())
    for n, src in zip(s["oki"], ("sf2_18.11c", "sf2_19.12c")):
        open(os.path.join(out, n), "wb").write(open(os.path.join(oki, src), "rb").read())
    plds = os.environ.get("CPS1_PLDS", os.path.join(os.path.expanduser("~/MAME"), s["zip"]))
    if plds:
        with zipfile.ZipFile(plds) as z:
            for n, src in s["plds"].items():
                open(os.path.join(out, n), "wb").write(z.read(src))
    else:
        print("no PLDs written (CPS1_PLDS empty)")
    print("packed", name, out)


if __name__ == "__main__":
    if len(sys.argv) != 7 or sys.argv[1] not in SETS:
        sys.exit(__doc__)
    pack(*sys.argv[1:7])
