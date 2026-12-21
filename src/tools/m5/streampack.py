#!/usr/bin/env python3
"""Call/repeat packing of the milestone 5 driver's streams (tools/m5/z80/driver.c, code $8D).

A stream is a list of events (a note with its length and gate, a rest, a patch change ...).
Where a run of events already appears earlier in the song (in any of its streams, or earlier
in the same stream, such as FF2's repeated bars and sections), the packed stream plays it from
there instead of holding a second copy:

    $8D lo hi n r     call: run n events from address hi:lo, r times in a row, then go on
                      after the call (n, r 1-255; the events there may hold calls themselves,
                      up to M5_CALL_DEPTH levels)

A call counts as one event of the run that holds it. Runs never hold a loop point, a jump or
an end ($86-$88). The parse is greedy (at each event the earlier run that saves the most bytes,
found through 4-event hashes) and repeats of the run right after it become r.

API: pack(streams) with streams = [(kind, bytes)] (kind 1 FM, 2 OKI) gives the packed token
lists; layout(packed, bases) the bytes per stream for given base addresses; expand(...) runs
the driver's call rules on the bytes and returns the event list (checked against the input).
"""
import collections

CALL = 0x8D
DEPTH = 4                    # the driver's call stack per channel
CTRL = (0x86, 0x87, 0x88)
ARGS = {0x80: 'L', 0x81: 1, 0x82: 1, 0x83: 2, 0x84: 1, 0x85: 1, 0x86: 0, 0x87: 0, 0x88: 0,
        0x89: 1, 0x8A: 2, 0x8B: 'L', 0x8C: 1, CALL: 4}


def _len_at(d, i):
    return 2 if d[i] & 0x80 else 1


def event_size(d, i, kind):
    b = d[i]
    if b < 0x80:
        n = 1 + _len_at(d, i + 1)
        if kind == 1:
            n += _len_at(d, i + n)
        return n
    a = ARGS.get(b)
    if a is None:
        raise ValueError(f'unknown code ${b:02X} at {i}')
    return 1 + (_len_at(d, i + 1) if a == 'L' else a)


def tokens(d, kind):
    out, i = [], 0
    while i < len(d):
        n = event_size(d, i, kind)
        out.append(bytes(d[i:i + n]))
        i += n
    return out


def pack(streams, min_save=1, max_cands=512):
    """streams: [(kind, bytes)] -> packed: per stream a list of ('lit', bytes) or
    ('call', stream, token index in that packed stream, n, r)."""
    ids, uid = {}, [0]
    toks, tid = [], []
    for kind, d in streams:
        t = tokens(d, kind)
        toks.append(t)
        row = []
        for x in t:
            if x[0] in CTRL:
                uid[0] -= 1
                row.append(uid[0])          # never matches
            else:
                row.append(ids.setdefault((kind, x), len(ids)))
        tid.append(row)
    size = [[len(x) for x in t] for t in toks]
    K = 4
    index = collections.defaultdict(list)      # 4-event hash -> [(stream, start)]
    packed = []
    # per stream: original index -> packed token index at boundaries; packed token depth
    bound = []
    depth = []
    for s, row in enumerate(tid):
        out, b, dp = [], {}, []
        i = 0
        n_row = len(row)
        pending = []           # positions whose K-gram becomes valid once parsed
        while i < n_row:
            best = None
            b[i] = len(out)
            if i + K <= n_row:
                key = tuple(row[i:i + K])
                for (s2, j) in reversed(index.get(key, ())[-max_cands:]):
                    b2 = bound[s2] if s2 < s else b
                    if j not in b2:
                        continue
                    lim = n_row - i if s2 != s else min(n_row - i, i - j)
                    src = tid[s2]
                    L = 0
                    mx = len(src) - j
                    while L < lim and L < mx and src[j + L] == row[i + L]:
                        L += 1
                    # the longest L that ends on a boundary, keeps the depth and n <= 255
                    while L >= K:
                        e = j + L
                        if e in b2 and b2[e] - b2[j] <= 255:
                            dps = dp if s2 == s else depth[s2]
                            if max(dps[b2[j]:b2[e]]) + 1 <= DEPTH:
                                break
                        L -= 1
                    if L < K:
                        continue
                    save = sum(size[s][i:i + L]) - 5
                    if save >= min_save and (best is None or save > best[0]):
                        best = (save, s2, j, L)
            if best is None:
                out.append(('lit', toks[s][i]))
                dp.append(0)
                pending.append(i)
                i += 1
            else:
                _, s2, j, L = best
                b2 = bound[s2] if s2 < s else b
                dps = dp if s2 == s else depth[s2]
                r = 1
                while (r < 255 and i + (r + 1) * L <= n_row and
                       row[i + r * L:i + (r + 1) * L] == tid[s2][j:j + L]):
                    r += 1
                out.append(('call', s2, b2[j], b2[j + L] - b2[j], r))
                dp.append(max(dps[b2[j]:b2[j + L]]) + 1)
                for k in range(i, i + r * L):
                    pending.append(k)
                i += r * L
            # index the K-grams that start at parsed positions (a target must start on a
            # boundary: only those are tried)
            while pending and pending[0] + K <= i:
                p = pending.pop(0)
                if p in b:
                    index[tuple(row[p:p + K])].append((s, p))
        b[i] = len(out)
        for p in pending:
            if p in b and p + K <= n_row:
                index[tuple(row[p:p + K])].append((s, p))
        packed.append(out)
        bound.append(b)
        depth.append(dp)
    return packed


def layout(packed, bases):
    """Bytes of each packed stream at its base address; calls resolved."""
    offs = []
    for out in packed:
        o, pos = [], 0
        for t in out:
            o.append(pos)
            pos += len(t[1]) if t[0] == 'lit' else 5
        o.append(pos)
        offs.append(o)
    res = []
    for s, out in enumerate(packed):
        b = bytearray()
        for t in out:
            if t[0] == 'lit':
                b += t[1]
            else:
                _, s2, k, n, r = t
                a = bases[s2] + offs[s2][k]
                b += bytes([CALL, a & 255, a >> 8, n, r])
        res.append(bytes(b))
    return res


def expand(mem, base, kind, max_events=1 << 20):
    """The event sequence the driver plays from base (mem: address -> byte, e.g. a bytes-like
    window or dict), with its call rules, up to the stream's jump or end; bounded by
    max_events."""
    out = []
    pc = base
    stack = []         # [start, n, reps_left, n_left, ret]
    while len(out) < max_events:
        b = mem[pc]
        if b == CALL:
            a = mem[pc + 1] | mem[pc + 2] << 8
            n, r = mem[pc + 3], mem[pc + 4]
            if len(stack) >= DEPTH or n == 0 or r == 0:
                raise ValueError(f'bad call at {pc:04X}')
            stack.append([a, n, r, n, pc + 5])
            pc = a
            continue
        n = event_size(mem, pc, kind)
        ev = bytes(mem[pc + k] for k in range(n))
        out.append(ev)
        pc += n
        if b in (0x87, 0x88) and not stack:
            break
        if b in CTRL and stack:
            raise ValueError(f'control code inside a call at {pc - n:04X}')
        while stack:
            top = stack[-1]
            top[3] -= 1
            if top[3] > 0:
                break
            top[2] -= 1
            if top[2] > 0:
                top[3] = top[1]
                pc = top[0]
                break
            pc = top[4]
            stack.pop()
    return out


class Mem:
    def __init__(self, image, base):
        self.image, self.base = image, base

    def __getitem__(self, a):
        return self.image[a - self.base]
