#!/usr/bin/env python3
"""Catalogue of FF2's sampled instruments for milestone 5: every sample of the driver's
directory, the instruments that use it (ADSR/GAIN, pitch scale), and where songs and sound
effects play them (programs and key ranges).

Sources (all from the user's ROM): the driver ARAM rebuilt from the ROM's upload blocks
(out/m5/driver_aram.bin), the 21 song blocks (uploaded to $0D20), and the effect list at
$18A2 (priority byte, then 8 voice pointers per effect, in the driver ARAM).

usage: catalog.py <driver_aram.bin> <rom.sfc> <out.json> [--md]   (--md prints a Markdown table)
"""
import collections
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import capsnes_seq as cs  # noqa: E402
import pitch as pt  # noqa: E402

DIR_N = 41


def songs_from_rom(rom):
    out = []
    for m in re.finditer(rb'\x20\x0d\x0d\x30', rom):
        o = m.start() - 2
        size = rom[o] | rom[o + 1] << 8
        out.append((o, rom[o + 4:o + 4 + size]))
    return out


def usage(ram, header, label, use, max_ticks=48 * 4 * 200):
    ptrs = [cs.be16(ram, header + 2 * i) for i in range(8)]
    for v, p in enumerate(ptrs):
        if p < 0x0200:
            continue
        try:
            tr = cs.parse_track(ram, p, max_ticks)
        except IndexError:
            continue
        prog = None
        for e in tr['events']:
            if e['k'] == 'prog':
                prog = e['v']
            elif e['k'] == 'note' and prog is not None:
                use[prog][label].append(e['key'])


def main():
    a = sys.argv[1:]
    base = open(a[0], 'rb').read()
    rom = open(a[1], 'rb').read()
    info = cs.locate(base)
    ins = cs.instruments(base, info)
    use = collections.defaultdict(lambda: collections.defaultdict(list))
    for i, (o, blk) in enumerate(songs_from_rom(rom)):
        ram = bytearray(base)
        ram[0x0D20:0x0D20 + len(blk)] = blk
        usage(bytes(ram), 0x0D20, f'song {i}', use)
    for i in range(128):
        h = cs.be16(base, info['song_list'] + 2 * i)
        if h == 0:
            continue
        if not (0x1900 <= h < 0x2900):
            break
        usage(base, h + 1, f'sfx {i}', use, 48 * 4 * 16)
    rows = []
    for k in sorted(ins):
        if k > 40:
            break
        v = ins[k]
        pcm, _ = cs.brr_decode(base, v['sample'])
        looped = v['loop'] != v['sample']
        li = (v['loop'] - v['sample']) // 9 * 16
        f0 = pt.f0_of(pcm, li) if looped else None
        ratio = v['pitch_scale'] / 256 * 0x10B0 / 4096
        off = round(69 - 96 + 12 * __import__('math').log2(f0 * ratio / 440)) if f0 else None
        users = use.get(k, {})
        keys = [x for ks in users.values() for x in ks]
        rows.append(dict(prog=k, srcn=v['srcn'], start=v['sample'], loop=v['loop'], samples=len(pcm),
                         loop_at=li if looped else None, adsr1=v['adsr1'], adsr2=v['adsr2'],
                         gain=v['gain'], pitch_scale=v['pitch_scale'], pitch_offset=off,
                         key_lo=min(keys) if keys else None, key_hi=max(keys) if keys else None,
                         notes=len(keys), users=sorted(users, key=lambda s: (s.split()[0], int(s.split()[1])))))
    json.dump(rows, open(a[2], 'w'), indent=1)
    if '--md' in a:
        print('| Prog | Sample | BRR samples | Loop at | ADSR1/2 | GAIN | Pitch scale | Sounds (key +) '
              '| Keys | Notes | Used by |')
        print('|---|---|---|---|---|---|---|---|---|---|---|')
        for r in rows:
            us = r['users']
            songs = [u.split()[1] for u in us if u.startswith('song')]
            sfx = [u.split()[1] for u in us if u.startswith('sfx')]
            txt = (('songs ' + ','.join(songs)) if songs else '') + \
                  ('; ' if songs and sfx else '') + (('sfx ' + ','.join(sfx)) if sfx else '')
            print(f"| {r['prog']} | ${r['srcn']:02X} | {r['samples']} | "
                  f"{r['loop_at'] if r['loop_at'] is not None else 'one-shot'} | "
                  f"{r['adsr1']:02X}/{r['adsr2']:02X} | {r['gain']:02X} | ${r['pitch_scale'] & 0xFFFF:04X} | "
                  f"{'' if r['pitch_offset'] is None else '%+d' % r['pitch_offset']} | "
                  f"{'' if r['key_lo'] is None else '%d-%d' % (r['key_lo'], r['key_hi'])} | {r['notes']} | "
                  f"{txt or '-'} |")


if __name__ == '__main__':
    main()
