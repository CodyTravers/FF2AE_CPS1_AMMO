"""Every sprite frame FF2 shows, from call recordings (tools/capture/session.lua).

usage: python3 -I sprite_scan.py <out pickle> <calls file>...

A calls file's lines hold the object area ($1000-$1B71) before (C lines) and
after (P lines) each recorded call; the file's header lists the globals in
order. For every active object slot of every line, while the area $ADC6 is
one of stage 1's (0-2):
  main sprite  (+32 bit 0): graphics set +2C, frame entry +36 (bank +38),
               palette id +5B (+2D is its base);
  overlay      (+32 bit 1): graphics set +39, frame entry +3F (bank +41),
               palette id +63 (FF2's scheduler $82:E211 copies +3A there).
Palette ids are counted only while FF2 draws that part ($82:E3A2: +33 and
+34 have the bit, +34 bit 7 clear).
A graphics set is a run-time slot X of FF2's table at $7E:A721 (count) /
$A722 (24-bit address); X is resolved through the table in the same line's
globals when they hold $A721, else through the work-RAM dumps (wram_<frame>.bin,
same directory) near the call (Dumps.resolve: verified when a dump holds the
same object with that set, an object of the same kind with it, or it as the
area's set $ADDE, or when the dumps on both sides agree).

The pickle holds a dict:
  frames   Counter (address, entry, kind) -> recorded frames it was seen in
           (kind 0 main, 1 overlay); a set resolved through a dump that does
           not hold the same object counts only when the same kind of object
           has been verified with that address
  pals     Counter (kind, palette id, type, area) -> frames (kind 2: a main
           sprite drawn with a +5B other than its +2D)
  keys     Counter (descriptor, type, kind, address) -> frames
  stats    Counter of what was skipped and why
"""
import glob
import os
import pickle
import re
import sys
from collections import Counter
from multiprocessing import Pool

AREA, AREA_LEN = 0x1000, 0xB72
SLOTS = [0x1000, 0x10B8] + [0x1170 + i * 0xB7 for i in range(14)]
STAGE1_AREAS = tuple(int(a) for a in os.environ.get("SCAN_AREAS", "0,1,2").split(","))   # the areas scanned


def parse_header(line):
    """{address: hex offset in the globals field} from '# entry ... globals a:n,...'."""
    m = re.search(r"globals (\S+)", line)
    offs, pos = {}, 0
    for item in m.group(1).split(","):
        a, n = item.split(":")
        offs[int(a, 16)] = (pos, int(n, 16))
        pos += int(n, 16) * 2
    return offs


def g_byte(offs, g, addr):
    """A byte of the globals field, or None when the recording does not hold it."""
    for a, (pos, n) in offs.items():
        if a <= addr < a + n:
            p = pos + (addr - a) * 2
            return int(g[p:p + 2], 16)
    return None


class Dumps:
    """Work-RAM dumps of one recording directory: graphics set tables and $ADC6."""

    def __init__(self, d):
        self.frames = []
        self.tables = {}
        self.area = {}
        self.slots = {}
        self.adde = {}
        for p in sorted(glob.glob(os.path.join(d, "wram_*.bin"))):
            f = int(os.path.basename(p)[5:-4])
            w = open(p, "rb").read()
            self.frames.append(f)
            self.tables[f] = [(w[0xA721 + x], w[0xA722 + x] | (w[0xA723 + x] << 8) | (w[0xA724 + x] << 16))
                              for x in range(0, 0x40, 4)]
            self.area[f] = w[0xADC6]
            self.slots[f] = {s: (w[s] & 0x80, w[s + 1] | (w[s + 2] << 8), w[s + 3], w[s + 0x2C], w[s + 0x39])
                             for s in SLOTS}
            self.adde[f] = w[0xADDE]

    def by_distance(self, frame):
        return sorted(self.frames, key=lambda f: abs(f - frame))

    def resolve(self, frame, x, slot, desc, typ, kind):
        """(address, verified): verified when a dump holds the same object
        (slot, descriptor, type) with the same set, which it then holds; when
        a dump of the same area has an object of the same descriptor and type
        with that set (+2C), or has it as the area's set $ADDE; or when the
        dumps on both sides of the frame hold the same address in use there;
        else the nearest dump where the set is in use."""
        order = self.by_distance(frame)
        for f in order[:4]:
            act, d, t, s2c, s39 = self.slots[f][slot]
            if act and d == desc and t == typ and (s39 if kind else s2c) == x:
                cnt, addr = self.tables[f][x >> 2]
                if cnt:
                    return addr, True
        here = self.area[order[0]] if order else None
        for f in order[:4]:
            if self.area[f] != here or not self.tables[f][x >> 2][0]:
                continue
            if self.adde[f] == x or (kind == 0 and any(
                    act and d == desc and t == typ and s2c == x for act, d, t, s2c, _ in self.slots[f].values())):
                return self.tables[f][x >> 2][1], True
        before = [f for f in self.frames if f <= frame]
        after = [f for f in self.frames if f >= frame]
        if before and after:
            a, b = self.tables[before[-1]][x >> 2], self.tables[after[0]][x >> 2]
            if a[0] and b[0] and a[1] == b[1]:
                return a[1], True
        for f in order[:3]:
            cnt, addr = self.tables[f][x >> 2]
            if cnt:
                return addr, False
        return None, False

    def adc6(self, frame):
        order = self.by_distance(frame)
        return self.area[order[0]] if order else None


def scan_file(path):
    frames, pals, keys, stats = Counter(), Counter(), Counter(), Counter()
    dumps = Dumps(os.path.dirname(path))
    offs = None
    frame = None
    cur = set()            # (kind, X or address, entry, ...) seen in the current recorded frame

    def flush():
        for item in cur:
            if item[0] == "f":
                frames[item[1:]] += 1
            elif item[0] == "p":
                pals[item[1:]] += 1
            else:
                keys[item[1:]] += 1
        cur.clear()

    with open(path) as fh:
        for line in fh:
            c = line[0]
            if c == "#":
                offs = parse_header(line)
                continue
            if c not in "CP" or offs is None:
                continue
            parts = line.split()
            if c == "C":
                fr = int(parts[1])
                if fr != frame:
                    flush()
                    frame = fr
            if frame is None:
                continue
            g = parts[-1]
            if len(g) < AREA_LEN * 2:
                stats["short line"] += 1
                continue
            area = g_byte(offs, g, 0xADC6)
            if area is None:
                area = dumps.adc6(frame)
            if area not in STAGE1_AREAS:
                stats["line outside stage 1"] += 1
                continue
            in_line = 0xA721 in offs and offs[0xA721][1] >= 0x40
            for s in SLOTS:
                o = (s - AREA) * 2
                m = bytes.fromhex(g[o:o + 0xB7 * 2])
                if not (m[0] & 0x80):
                    continue
                desc = m[1] | (m[2] << 8)
                for kind, flag, setb, eb, palb in ((0, 1, 0x2C, 0x36, 0x5B), (1, 2, 0x39, 0x3F, 0x3A)):
                    if not (m[0x32] & flag):
                        continue
                    entry = m[eb] | (m[eb + 1] << 8) | (m[eb + 2] << 16)
                    if (entry & 0xFFFF) < 0x8000:
                        stats[f"kind {kind}: entry below $8000"] += 1
                        continue
                    x = m[setb]
                    if x > 0x3C or x & 3:
                        stats[f"kind {kind}: set {x:#x} not a slot"] += 1
                        continue
                    if in_line:
                        cnt = g_byte(offs, g, 0xA721 + x)
                        addr = g_byte(offs, g, 0xA722 + x) | (g_byte(offs, g, 0xA723 + x) << 8) | \
                            (g_byte(offs, g, 0xA724 + x) << 16)
                        sure = True
                        if not cnt:
                            addr = None
                    else:
                        addr, sure = dumps.resolve(frame, x, s, desc, m[3], kind)
                    if addr is None:
                        stats[f"kind {kind}: set free in the nearest dumps"] += 1
                        continue
                    stats[f"kind {kind}: set {'verified' if sure else 'unverified'}"] += 1
                    entry |= 0x800000
                    cur.add(("f", addr, entry, kind, desc, m[3], sure))
                    if sure:
                        cur.add(("k", desc, m[3], kind, addr))
                    if m[0x33] & m[0x34] & flag and not (m[0x34] & 0x80):     # drawn ($82:E3A2)
                        cur.add(("p", kind, m[0x5B] if kind == 0 else m[0x63], m[3], area))
                        if kind == 0 and m[0x2D] != m[0x5B]:
                            cur.add(("p", 2, m[0x5B], m[3], area))
                    stats[f"kind {kind} objects"] += 1
    flush()
    stats["files"] += 1
    return frames, pals, keys, stats


def scan(paths, workers=2):
    raw = Counter()
    out = dict(frames=Counter(), pals=Counter(), keys=Counter(), stats=Counter())
    with Pool(workers) as pool:
        for i, (f, p, k, s) in enumerate(pool.imap_unordered(scan_file, paths)):
            raw.update(f)
            out["pals"].update(p)
            out["keys"].update(k)
            out["stats"].update(s)
            print(f"  scanned {i + 1}/{len(paths)}", file=sys.stderr, flush=True)
    # an unverified set counts only when that kind of object (descriptor, type,
    # main/overlay) has been verified with the same address
    good = {(d, t, k, a) for (a, e, k, d, t, sure) in raw if sure}
    for (a, e, k, d, t, sure), n in raw.items():
        if sure or (d, t, k, a) in good:
            out["frames"][(a, e, k)] += n
        else:
            out["stats"][f"kind {k}: dropped, unverified address ${a:06X} for ${d:04X}/${t:02X}"] += n
    return out


def main():
    dst, paths = sys.argv[1], sys.argv[2:]
    res = scan(paths, int(os.environ.get("SCAN_WORKERS", "2")))
    pickle.dump(res, open(dst, "wb"))
    print(f"{len(res['frames'])} (address, entry, kind) from {len(paths)} files")
    for k, v in sorted(res["stats"].items()):
        print(f"  {k}: {v}")


if __name__ == "__main__":
    main()
