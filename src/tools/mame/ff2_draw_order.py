"""FF2's draw order per frame dump: the list $82:E29B builds and the order the draw pass $82:E2B0 takes it in,
against each object's sprite priority, and the OAM it wrote.

usage: python3 -I ff2_draw_order.py <dump base>...

$82:E29B appends an object to the list (the tail in $014A, the head at $0148, links at +27); the draw pass
($82:E2C5-$82:E2F4) repeatedly takes the remaining object with the largest depth (+15; ties: the earlier in
the list) and draws it ($82:E3A2, unless +34 bit 7 / bit 6), so its pieces go into OAM in that order and an
earlier OAM entry is in front of a later one whatever their priority bits (SNES: sprite against sprite by
OAM index, then the winning pixel's priority against the backgrounds). Per dump: the objects in draw order
(slot base, type, depth, the draw word +29's priority bits), then each pair of OAM entries, the earlier at
priority 2 and the later at 3, whose boxes overlap on screen (a priority-2 sprite in front of a priority-3
one: where its pixels lie under BG high-priority pixels FF2 shows the background there, not the sprite
behind).
"""
import sys

SIZES = {0: ((8, 8), (16, 16)), 1: ((8, 8), (32, 32)), 2: ((8, 8), (64, 64)), 3: ((16, 16), (32, 32)),
         4: ((16, 16), (64, 64)), 5: ((32, 32), (64, 64)), 6: ((16, 32), (32, 64)), 7: ((16, 32), (32, 32))}


def w16(b, a):
    return b[a] | (b[a + 1] << 8)


def order(w):
    seq, a, n = [], w16(w, 0x0148), 0
    while a and n < 64:
        seq.append(a)
        a, n = w16(w, a + 0x27), n + 1
    out = []
    left = list(seq)
    while left:
        best = left[0]
        for o in left[1:]:
            if w16(w, o + 0x15) > w16(w, best + 0x15):
                best = o
        left.remove(best)
        out.append(best)
    return seq, out


def oam(base):
    o = open(base + ".oam", "rb").read()
    mode = 3
    try:
        for line in open(base + ".ppu"):
            f = line.split()
            if f[:1] == ["oam"]:
                mode = int(f[f.index("mode") + 1])
    except OSError:
        pass
    ents = []
    for i in range(128):
        x, y, t, at = o[4 * i], o[4 * i + 1], o[4 * i + 2], o[4 * i + 3]
        hi = (o[512 + i // 4] >> (2 * (i % 4))) & 3
        x |= (hi & 1) << 8
        if x >= 256:
            x -= 512
        wd, ht = SIZES[mode][(hi >> 1) & 1]
        if y >= 224 and y + ht <= 256:
            continue
        if y >= 224:
            y -= 256
        if x + wd <= 0 or x >= 256:
            continue
        ents.append((i, x, y, wd, ht, (at >> 4) & 3, t | ((at & 1) << 8)))
    return ents


def main(bases):
    for base in bases:
        w = open(base + ".wram", "rb").read()
        seq, drawn = order(w)
        desc = []
        for o in drawn:
            pri = (w16(w, o + 0x29) >> 12) & 3
            skip = "" if not (w[o + 0x34] & 0xC0) else " (not drawn)"
            desc.append(f"{o:04x} type {w[o + 3]:02x} depth {w16(w, o + 0x15)} pri {pri}{skip}")
        print(f"{base.split('/')[-1]}: list {' '.join(f'{a:04x}' for a in seq)}; drawn: " + "; ".join(desc))
        ents = oam(base)
        pairs = []
        for a in range(len(ents)):
            for b in range(a + 1, len(ents)):
                i, xi, yi, wi, hi, pi, _ = ents[a]
                j, xj, yj, wj, hj, pj, _ = ents[b]
                if pi == 2 and pj == 3 and xi < xj + wj and xj < xi + wi and yi < yj + hj and yj < yi + hi:
                    pairs.append((i, j))
        print(f"  OAM: {len(ents)} entries on screen; priority-2 entries before an overlapping priority-3 one: "
              f"{len(pairs)} {pairs[:12]}")


if __name__ == "__main__":
    main(sys.argv[1:])
