"""Check the user's Final Fight 2 ROM against the known USA dump and write the clean image.

usage: python3 -I check_rom.py <ff2.sfc> <clean copy out>

Accepted: the 1,310,720-byte USA image, or the same image behind a 512-byte copier header (stripped).
Checked: size, the internal header at $7FC0 (LoROM), its checksum pair, then CRC32 and SHA-256 of the whole
image. Exit 0 and the clean image written; exit 2 and a reason on anything else.
"""
import hashlib
import sys
import zlib

SIZE = 1310720
CRC32 = "8c37ff55"
SHA256 = "744d1a16c3f99970283597ae8f43b7c3621c5f995c4566ef24b8d70b0692007b"
TITLE = b"FINAL FIGHT 2        "
HDR = 0x7FC0                       # LoROM internal header
MAP_MODE, REGION = 0x30, 0x01      # LoROM fast; North America
CHECKSUM, COMPLEMENT = 0xBAAE, 0x4551


def refuse(msg):
    print(f"ROM REFUSED: {msg}", file=sys.stderr)
    print("This builder needs Final Fight 2 (USA) for the Super NES, an unmodified dump "
          f"({SIZE} bytes, CRC32 {CRC32}, SHA-256 {SHA256}).", file=sys.stderr)
    sys.exit(2)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    try:
        d = open(sys.argv[1], "rb").read()
    except OSError as e:
        refuse(f"cannot read {sys.argv[1]}: {e.strerror}")
    note = ""
    if len(d) == SIZE + 512:
        if any(d[512:SIZE + 512][HDR + i] != TITLE[i] for i in range(len(TITLE))):
            refuse(f"{len(d)} bytes (a 512-byte copier header?), but no FF2 header behind it")
        d, note = d[512:], " (512-byte copier header stripped)"
    if len(d) != SIZE:
        refuse(f"size {len(d)} bytes, want {SIZE}")
    h = d[HDR:HDR + 32]
    if h[:21] != TITLE:
        refuse(f"internal title {h[:21]!r}, want {TITLE!r}")
    if h[21] != MAP_MODE or h[25] != REGION:
        refuse(f"map mode {h[21]:#04x} / region {h[25]:#04x}, want {MAP_MODE:#04x} / {REGION:#04x} (USA)")
    comp, cks = int.from_bytes(h[28:30], "little"), int.from_bytes(h[30:32], "little")
    if (comp, cks) != (COMPLEMENT, CHECKSUM):
        refuse(f"header checksum {cks:#06x} / complement {comp:#06x}, want {CHECKSUM:#06x} / {COMPLEMENT:#06x}")
    crc = f"{zlib.crc32(d) & 0xFFFFFFFF:08x}"
    sha = hashlib.sha256(d).hexdigest()
    if crc != CRC32 or sha != SHA256:
        refuse(f"CRC32 {crc}, SHA-256 {sha}: the header is FF2 (USA) but the data differs (bad dump or patched)")
    open(sys.argv[2], "wb").write(d)
    print(f"ROM ok: Final Fight 2 (USA), CRC32 {crc}, SHA-256 {sha}{note}")


if __name__ == "__main__":
    main()
