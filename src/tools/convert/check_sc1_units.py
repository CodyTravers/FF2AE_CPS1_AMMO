"""Check a rebuilt asset folder's scroll1 cells against an earlier build's: every cell shows the same pixels.

usage: python3 -I check_sc1_units.py <old assets dir> <new assets dir>

The new build must hold one tile in both halves of every scroll1 unit (cps1_board.Sc1Tiles). For each
generated array the two builds share (same name, same length), each word that differs must be a scroll1
code in both, and the new code's tile must be what the old code showed in that cell: the old unit's
tile when its halves are equal, else the half of the cell's column parity (MAME's rule, even columns the
left half). The arrays hold (code, attribute) pairs in rows of an even number of cells, so a cell's
column parity is the parity of its pair index plus one constant per array, which the check finds and
then holds every cell of the array to. Prints the arrays checked and any cell that fails.
"""
import glob
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from cps1_board import board  # noqa: E402

B = board()


def arrays(path):
    out = {}
    for f in glob.glob(os.path.join(path, "*.c")):
        for name, body in re.findall(r"const [a-z ]+?(\w+)\[\d+\] = \{(.*?)\};", open(f).read(), re.S):
            out[os.path.basename(f) + ":" + name] = [int(v, 0) for v in re.findall(r"0x[0-9a-fA-F]+|\b\d+\b", body)]
    return out


def halves(g, code):
    o = B.gfx_offset("sc1", code)
    d = g[o:o + 64]
    return bytes(b for r in range(8) for b in d[r * 8:r * 8 + 4]), bytes(b for r in range(8) for b in d[r * 8 + 4:r * 8 + 8])


def is_sc1(code):
    return any(a <= code <= b for a, b in B.ranges["sc1"])


def main():
    old, new = sys.argv[1:3]
    go, gn = open(os.path.join(old, "gfx.bin"), "rb").read(), open(os.path.join(new, "gfx.bin"), "rb").read()
    for a, b in B.ranges["sc1"]:
        for c in range(a, b + 1):
            h0, h1 = halves(gn, c)
            assert h0 == h1, f"new 0x{c:04x}: halves differ"
    ao, an = arrays(old), arrays(new)
    bad = 0
    for k in sorted(set(ao) & set(an)):
        o, n = ao[k], an[k]
        if len(o) != len(n):
            print(f"{k}: lengths {len(o)} / {len(n)}")
            bad += 1
            continue
        diffs = [i for i in range(len(o)) if o[i] != n[i]]
        if not diffs:
            continue
        pair_cells, exact = [], 0
        for i in diffs:
            if not (is_sc1(o[i]) and is_sc1(n[i])):
                print(f"{k}[{i}]: 0x{o[i]:04x} -> 0x{n[i]:04x} not a scroll1 code change")
                bad += 1
                continue
            h0, h1 = halves(go, o[i])
            t = halves(gn, n[i])[0]
            if h0 == h1:
                if t != h0:
                    print(f"{k}[{i}]: 0x{o[i]:04x} -> 0x{n[i]:04x} another tile")
                    bad += 1
                exact += 1
            else:
                pair_cells.append((i, t == h0, t == h1))
        ks = [kk for kk in (0, 1) if all((ok0 if ((i // 2) + kk) & 1 == 0 else ok1) for i, ok0, ok1 in pair_cells)]
        if pair_cells and not ks:
            print(f"{k}: {len(pair_cells)} two-tile cells, no column parity shows them all")
            bad += 1
        print(f"{k}: {len(diffs)} words changed, {exact} one-tile cells equal, {len(pair_cells)} two-tile cells "
              f"equal at their column's half" + (f" (parity constant {ks})" if pair_cells else ""))
    print("FAIL" if bad else "OK: every changed cell shows the same pixels")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
