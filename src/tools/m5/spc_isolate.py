#!/usr/bin/env python3
"""Solo some instruments of a song in an .spc: every sample-directory entry except the kept
sample numbers is pointed at one inaudible BRR block (end + loop flags, constant data), so the
song plays on unchanged (same driver, envelopes, echo, pitch) but only the kept samples sound.
Voices already playing a silenced sample finish their current pass first (skip the first
second or so of the render).

usage: spc_isolate.py <in.spc> <out.spc> <srcn>[,<srcn>...]   (hex or decimal)
"""
import sys

DIR = 0x2900          # FF2 driver's sample directory (DSP DIR register $29)
DIR_END = 0x29A4      # the instrument table follows it: 41 entries (0-$28)
OFS = 0x100           # ARAM offset in an .spc file


def main():
    src, dst, keep = sys.argv[1], sys.argv[2], {int(x, 0) for x in sys.argv[3].split(',')}
    spc = bytearray(open(src, 'rb').read())
    ram = memoryview(spc)[OFS:OFS + 0x10000]
    ent = []
    for n in range((DIR_END - DIR) // 4):
        a = DIR + 4 * n
        start = ram[a] | ram[a + 1] << 8
        loop = ram[a + 2] | ram[a + 3] << 8
        if start and loop >= start and (loop - start) % 9 == 0:
            ent.append((n, start, loop))
    kept = [(s, l) for n, s, l in ent if n in keep]
    lo = min(s for s, _ in kept)
    hi = max(l for _, l in kept) + 0x2000
    silent = next(s for n, s, l in ent if n not in keep and (s + 9 <= lo or s >= hi))
    # a looped constant (DC) instead of zeros: SPC players end a track after a few seconds of
    # digital silence; the DC is removed afterwards with a high-pass (render with
    # ffmpeg -af highpass=f=20)
    ram[silent:silent + 9] = bytes([0x43] + [0x77] * 8)
    for n, s, l in ent:
        if n not in keep:
            a = DIR + 4 * n
            ram[a:a + 4] = bytes([silent & 255, silent >> 8, silent & 255, silent >> 8])
    open(dst, 'wb').write(spc)
    print(f'kept {sorted(keep)}, silenced {len(ent) - len(kept)} entries at ${silent:04X}')


if __name__ == '__main__':
    main()
