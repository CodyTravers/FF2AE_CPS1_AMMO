#!/usr/bin/env python3
"""Compares note-ons of two MIDI files (e.g. VGMTrans's export against tools/m5/capsnes_seq.py's)
over a tick range: per track, the (tick, key) multisets, and the best-matching track pairs.
usage: midicmp.py <a.mid> <b.mid> [max tick]"""
import collections
import struct
import sys


def notes(path):
    d = open(path, 'rb').read()
    ntr, ppq = struct.unpack('>HH', d[10:14])
    pos, out = 14, []
    while pos < len(d):
        ln = struct.unpack('>I', d[pos + 4:pos + 8])[0]
        tr, p, t, run = d[pos + 8:pos + 8 + ln], 0, 0, 0
        evs = []
        while p < len(tr):
            v = 0
            while True:
                b = tr[p]; p += 1; v = (v << 7) | (b & 127)
                if b < 128:
                    break
            t += v
            st = tr[p]
            if st == 0xFF:
                l2 = tr[p + 2]; p += 3 + l2
                continue
            if st in (0xF0, 0xF7):
                p += 1; l2 = 0
                while True:
                    b = tr[p]; p += 1; l2 = (l2 << 7) | (b & 127)
                    if b < 128:
                        break
                p += l2
                continue
            if st & 0x80:
                run = st; p += 1
            hi = run & 0xF0
            n = 1 if hi in (0xC0, 0xD0) else 2
            args = tr[p:p + n]; p += n
            if hi == 0x90 and args[1] > 0:
                evs.append((t, args[0]))
        out.append(evs)
        pos += 8 + ln
    return ppq, out


def main():
    lim = int(sys.argv[3]) if len(sys.argv) > 3 else 1 << 30
    pa, A = notes(sys.argv[1])
    pb, B = notes(sys.argv[2])
    A = [collections.Counter(e for e in tr if e[0] < lim) for tr in A]
    B = [collections.Counter(e for e in tr if e[0] < lim) for tr in B]
    for i, a in enumerate(A):
        if not a:
            continue
        best = max(range(len(B)), key=lambda j: sum((a & B[j]).values()))
        common = sum((a & B[best]).values())
        print(f'A track {i}: {sum(a.values())} notes; best B track {best}: {sum(B[best].values())} notes, '
              f'{common} identical (tick, key)')


if __name__ == '__main__':
    main()
