"""FF2 (SNES) block decompressor, translated from the 65816 routine at $80:A454.

Routine contract (direct page 0):
  $03-$05  source, long (LoROM); $06-$08 destination, long; returns $06 = end address.
Stream layout, as the routine reads it:
  byte 0-1   n, little endian: the number of stream bytes that follow the header
             ($09 = n + 1, decremented before every read; the routine stops when it reaches 0,
             so exactly n bytes are consumed after the header).
  then       groups: one control byte, read MSB first. The routine keeps a 16-bit shift word
             $0B = $01cc and shifts it left once per item; the carry out of bit 15 (after the
             8th item) triggers the next control byte.
             bit 1: one literal byte, copied to the destination.
             bit 0: two bytes b1 b2; distance = (b1 >> 4) << 8 | b2, length = (b1 & $0F) + 3.
                    The routine copies with MVN inside the destination bank from (dst - distance)
                    to dst, one byte at a time ascending, so overlapping copies repeat bytes.
  The source pointer wraps from $FFFF to $8000 of the next bank (LoROM); the destination
  offset is a 16-bit Y register inside one bank.
"""
import sys


def lorom_off(addr):
    """CPU address (bank:addr, LoROM, $8000-$FFFF) -> file offset (headerless)."""
    bank = (addr >> 16) & 0x7F
    return bank * 0x8000 + ((addr & 0xFFFF) - 0x8000)


def unpack(rom, src, with_stats=False, bank=None, dst=0):
    """Decompress the block at CPU address src. Returns bytes (and stats if asked).

    Back-references are relative to the output position. A reference that reaches before the
    block start (or has distance 0) reads the destination bank as it was before the call, as
    MVN does; pass that bank's 64 KB image as `bank` (and the block's 16-bit start `dst`) to
    reproduce it. Without it those bytes come out as 0 and are counted in stats["undefined"].
    """
    off = lorom_off(src)
    n = rom[off] | (rom[off + 1] << 8)
    p = off + 2
    end = p + n
    mem = bytearray(bank) if bank is not None else bytearray(0x10000)
    known = bytearray(0x10000) if bank is None else None
    y = dst
    lits = refs = undef = 0
    while p < end:
        ctl = rom[p]
        p += 1
        for bit in range(7, -1, -1):
            if p >= end:
                break
            if (ctl >> bit) & 1:
                mem[y] = rom[p]
                if known is not None:
                    known[y] = 1
                y = (y + 1) & 0xFFFF
                p += 1
                lits += 1
            else:
                if p + 1 >= end:          # the routine stops before reading the second byte
                    p = end
                    break
                b1, b2 = rom[p], rom[p + 1]
                p += 2
                dist = ((b1 >> 4) << 8) | b2
                for _ in range((b1 & 0x0F) + 3):
                    s_ = (y - dist) & 0xFFFF
                    mem[y] = mem[s_]
                    if known is not None:
                        known[y] = known[s_]
                        if not known[s_]:
                            undef += 1
                        known[y] = 1
                    y = (y + 1) & 0xFFFF
                refs += 1
    size = (y - dst) & 0xFFFF
    out = bytes(mem[(dst + i) & 0xFFFF] for i in range(size))
    if with_stats:
        return out, {"packed": n + 2, "n": n, "literals": lits, "refs": refs, "undefined": undef}
    return out


if __name__ == "__main__":
    rom = open(sys.argv[1], "rb").read()
    if len(rom) % 0x8000 == 0x200:
        rom = rom[0x200:]
    data, st = unpack(rom, int(sys.argv[2], 16), True)
    print("%s: %d bytes out, %d packed, %d literals, %d refs, %d undefined" % (sys.argv[2], len(data), st["packed"], st["literals"], st["refs"], st["undefined"]))
    if len(sys.argv) > 3:
        open(sys.argv[3], "wb").write(data)
