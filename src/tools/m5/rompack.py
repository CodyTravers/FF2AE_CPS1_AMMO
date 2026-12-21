#!/usr/bin/env python3
"""Builds the milestone 5 sound ROM (rcm_09.11a, 64 KB) from the driver and the songs.

Z80 view of the ROM (MAME cps1.cpp sub_map and the PAL SOU1 equations above it): $0000-$7FFF
is ROM $0000-$7FFF, fixed; $8000-$BFFF is a 16 KB window on ROM $8000-$BFFF (bank 0) or
$C000-$FFFF (bank 1), picked by the bank latch at $F004.

Layout: the driver (sdcc, from $0000) and then the fixed area up to M5_TABLE; the song table
at M5_TABLE ($7F00: count, then area and M5Song address per song; tools/m5/z80/song.h); each
song whole in one area: bank 0, bank 1 or the fixed area. Songs are placed largest first into
the bank with the most room, the fixed area only when no bank holds it with BANK_RESERVE left over;
no song may pass its area's end ($BFFF in a bank, the table in the fixed area). Each song is packed
with calls (tools/m5/streampack.py) and every stream is played back from the final image with
the driver's call rules and compared with the arranger's stream, event for event.

Song object at its address: M5Song (nchans, chan, ptr, tempo, init, patches: 11 bytes), the
chan pairs, the stream pointers, the init list ($FF ends), the patches (27 bytes each), the
packed streams.

Effects (tools/m5/sfxtable.py sfx.json, --sfx): placed first in the fixed area (any bank may
be selected while one plays): each FM effect as a song object, then the effect table (6 bytes
an effect: kind, priority, OKI phrase / length / attenuation or the FM song's address), its
address and count at M5_TABLE + $C0.

usage: rompack.py <driver.ihx> <songs.json | song.json> <out rom> [<byte map .txt>] [--sfx sfx.json]
       songs.json: [{"name", "chans": [[type, hw, hex]], "patches": [hex], "init": [[r, v]],
       "tempo"}] (tools/m5/songtable.py); song.json: one such song (tools/m5/arrange.py)
"""
import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import streampack as sp  # noqa: E402

TABLE = 0x7F00
WINDOW = 0x8000
BANK_SIZE = 0x4000
FIXED_AREA = 2
BANK_RESERVE = 1024       # kept free in each bank for later growth of its songs


def ihx_image(path):
    img = bytearray(0x10000)
    top = 0
    for line in open(path):
        line = line.strip()
        if not line.startswith(':'):
            continue
        raw = bytes.fromhex(line[1:])
        n, a, t = raw[0], raw[1] << 8 | raw[2], raw[3]
        if t == 0:
            img[a:a + n] = raw[4:4 + n]
            top = max(top, a + n)
    return img, top


def song_parts(song):
    streams = [(int(t), bytes.fromhex(d)) for t, _, d in song['chans']]
    packed = sp.pack(streams)
    sizes = [sum(len(x[1]) if x[0] == 'lit' else 5 for x in out) for out in packed]
    n = len(streams)
    init = b''.join(bytes([r, v]) for r, v in song['init']) + b'\xff'
    pat = b''.join(bytes.fromhex(p) for p in song['patches'])
    head = 11 + 2 * n + 2 * n + len(init) + len(pat)
    return dict(streams=streams, packed=packed, sizes=sizes, init=init, pat=pat, head=head,
                size=head + sum(sizes), raw=sum(len(d) for _, d in streams))


def emit(song, parts, base):
    n = len(parts['streams'])
    a_chan = base + 11
    a_ptr = a_chan + 2 * n
    a_init = a_ptr + 2 * n
    a_pat = a_init + len(parts['init'])
    a_str = a_pat + len(parts['pat'])
    bases, a = [], a_str
    for s in parts['sizes']:
        bases.append(a)
        a += s
    data = sp.layout(parts['packed'], bases)
    b = bytearray(struct.pack('<BHHHHH', n, a_chan, a_ptr, song['tempo'], a_init, a_pat))
    for t, hw, _ in song['chans']:
        b += bytes([int(t), int(hw)])
    for x in bases:
        b += struct.pack('<H', x)
    b += parts['init'] + parts['pat'] + b''.join(data)
    assert len(b) == parts['size']
    return bytes(b), bases


class View:
    """The Z80's view of the ROM image with one bank selected."""
    def __init__(self, img, bank):
        self.img, self.bank = img, bank

    def __getitem__(self, a):
        if a < WINDOW:
            return self.img[a]
        if a < WINDOW + BANK_SIZE:
            return self.img[WINDOW + self.bank * BANK_SIZE + a - WINDOW]
        raise IndexError(f'no ROM at {a:04X}')


def main():
    a = sys.argv[1:]
    sfx = None
    if '--sfx' in a:
        sfx = json.load(open(a[a.index('--sfx') + 1]))
        a = a[:a.index('--sfx')] + a[a.index('--sfx') + 2:]
    img, drv_end = ihx_image(a[0])
    src = json.load(open(a[1]))
    songs = src if isinstance(src, list) else [dict(src, name='main')]
    out = a[2]
    if drv_end > TABLE:
        raise SystemExit(f'driver ends at {drv_end:04X}, past the table')
    if len(songs) > 0x3F or 1 + 3 * len(songs) > 0xC0:
        raise SystemExit('too many songs')
    fx_start = drv_end
    fx_lines = []
    if sfx is not None:
        fxt = bytearray()
        fm_bytes = 0
        for e in sfx:
            if e['kind'] == 'fm':
                ps = song_parts(e)
                blob, bases = emit(e, ps, drv_end)
                img[drv_end:drv_end + len(blob)] = blob
                for (kind, d), sb in zip(ps['streams'], bases):
                    if sp.expand(View(img, 0), sb, kind) != sp.tokens(d, kind):
                        raise SystemExit(f"effect {e['id']}: a packed stream does not play back as arranged")
                fxt += bytes([1, e['prio']]) + struct.pack('<H', drv_end) + b'\0\0'
                drv_end += len(blob)
                fm_bytes += len(blob)
            elif e['kind'] == 'oki':
                # kind 3: looped (the length is the loop period)
                fxt += (bytes([3 if e.get('loop') else 2, e['prio'], e['phrase']])
                        + struct.pack('<H', e.get('loop') or e['len']) + bytes([e['att']]))
            else:
                fxt += bytes(6)
        tab = drv_end
        img[tab:tab + len(fxt)] = fxt
        drv_end += len(fxt)
        img[TABLE + 0xC0:TABLE + 0xC3] = struct.pack('<HB', tab, len(sfx))
        n_fm = sum(1 for e in sfx if e['kind'] == 'fm')
        n_oki = sum(1 for e in sfx if e['kind'] == 'oki')
        fx_lines.append(f'effects ${fx_start:04X}-${drv_end - 1:04X} ({drv_end - fx_start} bytes): {n_fm} FM '
                        f'effects {fm_bytes} bytes, table ${tab:04X} ({len(sfx)} entries, {n_oki} OKI)')
    parts = [song_parts(s) for s in songs]
    free = {0: BANK_SIZE, 1: BANK_SIZE, FIXED_AREA: TABLE - drv_end}
    area = {}
    for i in sorted(range(len(songs)), key=lambda i: -parts[i]['size']):
        sz = parts[i]['size']
        bank = max((0, 1), key=lambda k: free[k])
        if free[bank] - BANK_RESERVE >= sz:
            area[i] = bank
        elif free[FIXED_AREA] >= sz:
            area[i] = FIXED_AREA
        else:
            raise SystemExit(f"song {songs[i]['name']} ({sz} bytes) does not fit")
        free[area[i]] -= sz
    cur = {0: WINDOW, 1: WINDOW, FIXED_AREA: drv_end}
    table = bytearray([len(songs)])
    rows = []
    for i, s in enumerate(songs):
        k = area[i]
        base = cur[k]
        blob, bases = emit(s, parts[i], base)
        end = TABLE if k == FIXED_AREA else WINDOW + BANK_SIZE
        if base + len(blob) > end:
            raise SystemExit(f"song {s['name']} overruns its area ({base:04X} + {len(blob)} > {end:04X})")
        off = base if k == FIXED_AREA else WINDOW + k * BANK_SIZE + base - WINDOW
        img[off:off + len(blob)] = blob
        cur[k] += len(blob)
        table += bytes([k]) + struct.pack('<H', base)
        view = View(img, k if k != FIXED_AREA else 0)
        for (kind, d), sb in zip(parts[i]['streams'], bases):
            if sp.expand(view, sb, kind) != sp.tokens(d, kind):
                raise SystemExit(f"song {s['name']}: a packed stream does not play back as arranged")
        rows.append((i, s['name'], k, base, len(blob), parts[i]['raw']))
    img[TABLE:TABLE + len(table)] = table
    open(out, 'wb').write(bytes(img))
    names = {0: 'bank 0', 1: 'bank 1', FIXED_AREA: 'fixed'}
    lines = [f'driver $0000-${fx_start - 1:04X} ({fx_start} bytes); table ${TABLE:04X} ({len(table)} bytes)'] + fx_lines
    for i, name, k, base, n, raw in rows:
        lines.append(f'song {i + 1:2d} {name:12s} {names[k]:6s} ${base:04X}-${base + n - 1:04X} '
                     f'{n:6d} bytes (streams unrolled {raw})')
    for k in (0, 1, FIXED_AREA):
        cap = BANK_SIZE if k != FIXED_AREA else TABLE - drv_end
        lines.append(f'{names[k]}: {cap - free[k]} of {cap} bytes used, {free[k]} free')
    lines.append(f'total free {sum(free.values())} of {0x10000 - fx_start - 0x100} bytes after the driver')
    txt = '\n'.join(lines) + '\n'
    if len(a) > 3:
        open(a[3], 'w').write(txt)
    print(txt, end='')


if __name__ == '__main__':
    main()
