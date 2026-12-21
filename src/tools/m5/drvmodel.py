#!/usr/bin/env python3
"""Python model of the milestone 5 Z80 driver (tools/m5/z80/driver.c): runs a song's streams
(song.json from tools/m5/arrange.py) update by update and writes the timed YM2151/OKI write
log that tools/m5/render/ymrender plays. Keep it in step with driver.c; the deliverable is
always checked on the real driver in MAME.

usage: drvmodel.py <song.json> <out.log> <seconds>
"""
import json
import os
import sys

SOLO = {int(x) for x in os.environ.get('M5_SOLO', '').split(',') if x}

PERIOD = 64 * (1024 - 131) / 3579545.0
CODES = [0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14]
KCTAB = [(o << 4) | c for o in range(8) for c in CODES]
WRITE = 25e-6          # time between two register writes (Z80 loop plus YM2151 busy)


class Model:
    def __init__(self, song):
        self.s = song
        self.log = []
        self.t = 0.0
        self.patches = [bytes.fromhex(p) for p in song['patches']]

    def ym(self, r, v):
        self.log.append(f'{self.t:.7f} y {r & 255:02X} {v & 255:02X}')
        self.t += WRITE

    def oki(self, b):
        self.log.append(f'{self.t:.7f} o {b & 255:02X}')
        self.t += WRITE

    def fm_tl(self, c):
        p = self.patches[c['patch']]
        for op in range(4):
            tl = p[6 + op]
            if p[1] & (1 << op):
                tl = min(127, tl + c['att'])
            self.ym(0x60 + (op << 3) + c['hw'], tl)

    def fm_patch(self, c):
        p = self.patches[c['patch']]
        q = 2
        for r in range(6):
            for op in range(4):
                if r != 1:
                    self.ym(0x40 + (r << 5) + (op << 3) + c['hw'], p[q])
                q += 1
        self.ym(0x20 + c['hw'], 0xC0 | p[0])
        self.ym(0x38 + c['hw'], p[26])
        self.fm_tl(c)

    def rdlen(self, c):
        d = c['data']
        b = d[c['pc']]
        c['pc'] += 1
        if b & 0x80:
            v = ((b & 0x7F) << 8) | d[c['pc']]
            c['pc'] += 1
            return v
        return b

    def byte(self, c):
        b = c['data'][c['pc']]
        c['pc'] += 1
        return b

    def fm_pitch(self, c):
        p = (c['pitch'] + c['det']) & 0xFFFF
        n = min(95, p >> 6)
        self.ym(0x30 + c['hw'], (p << 2) & 255)
        self.ym(0x28 + c['hw'], KCTAB[n])

    def key_off(self, c):
        if c['type'] == 1:
            self.ym(0x08, c['hw'])
        c['keyed'] = 0

    def events(self, c):
        while c['wait'] <= 0:
            b = self.byte(c)
            if b < 0x80:
                if c['type'] == 1:
                    ln = self.rdlen(c)
                    g = self.rdlen(c)
                    c['target'] = b << 6
                    if not c['porta'] or c['pitch'] == 0xFFFF:
                        c['pitch'] = c['target']
                    if c['slur'] and c['keyed']:
                        self.fm_pitch(c)
                    else:
                        self.ym(0x08, c['hw'])
                        self.fm_pitch(c)
                        if not SOLO or c['idx'] in SOLO:
                            self.ym(0x08, 0x78 | c['hw'])
                        c['keyed'] = 1
                    if g:
                        c['gate'] = max(1, g + c['wait'])
                    else:
                        c['gate'] = 0
                    c['wait'] += ln
                else:
                    m = 1 << c['hw']
                    if not SOLO or c['idx'] in SOLO:
                        self.oki(m << 3)
                        self.oki(0x80 | b)
                        self.oki((m << 4) | c['att'])
                    c['wait'] += self.rdlen(c)
                continue
            if b == 0x80:
                self.key_off(c)
                c['gate'] = 0
                c['wait'] += self.rdlen(c)
            elif b == 0x81:
                c['patch'] = self.byte(c)
                if c['type'] == 1:
                    self.fm_patch(c)
            elif b == 0x82:
                c['att'] = self.byte(c)
                if c['type'] == 1:
                    self.fm_tl(c)
            elif b == 0x83:
                self.tempo = (self.byte(c) << 8) | self.byte(c)
            elif b == 0x84:
                c['slur'] = self.byte(c)
            elif b == 0x85:
                c['det'] = self.byte(c)
            elif b == 0x86:
                c['loop'] = c['pc']
            elif b == 0x87:
                if c['loop'] is not None:
                    c['pc'] = c['loop']
                else:
                    c['type'] = 0
            elif b == 0x89:
                self.ym(0x38 + c['hw'], self.byte(c))
            elif b == 0x8A:
                r = self.byte(c)
                self.ym(r, self.byte(c))
            elif b == 0x8B:
                c['wait'] += self.rdlen(c)
            elif b == 0x8C:
                c['porta'] = self.byte(c)
            else:
                self.key_off(c)
                c['type'] = 0
                return
            if c['type'] == 0:
                return

    def run(self, seconds):
        self.ym(0x14, 0x30)
        self.ym(0x01, 0x00)
        self.ym(0x0F, 0x00)
        for i in range(8):
            self.ym(0x08, i)
            for o in (0xE0, 0xE8, 0xF0, 0xF8):
                self.ym(o + i, 0x0F)
        self.oki(0x78)
        for r, v in self.s['init']:
            self.ym(r, v)
        self.chans = [dict(type=t, hw=h, data=bytes.fromhex(d), pc=0, loop=None, wait=0, gate=0,
                           patch=0, att=0, slur=0, keyed=0, idx=i, det=0, porta=0,
                           pitch=0xFFFF, target=0)
                      for i, (t, h, d) in enumerate(self.s['chans'])]
        self.tempo = self.s['tempo']
        acc = 0
        n = 0
        while n * PERIOD < seconds:
            n += 1
            self.t = max(self.t, n * PERIOD)
            acc += self.tempo
            ticks = acc >> 8
            acc &= 0xFF
            for c in self.chans:
                if c['type'] == 0:
                    continue
                if c['gate'] > 0:
                    c['gate'] -= ticks
                    if c['gate'] <= 0:
                        self.key_off(c)
                        c['gate'] = 0
                c['wait'] -= ticks
                if c['wait'] <= 0:
                    self.events(c)
                if c['type'] == 1 and c['pitch'] != c['target'] and c['pitch'] != 0xFFFF:
                    if not c['porta']:
                        c['pitch'] = c['target']
                    elif c['pitch'] < c['target']:
                        c['pitch'] = min(c['target'], c['pitch'] + c['porta'])
                    else:
                        c['pitch'] -= c['porta']
                        if c['pitch'] < c['target']:
                            c['pitch'] = c['target']
                    self.fm_pitch(c)
        return self.log


def main():
    song = json.load(open(sys.argv[1]))
    log = Model(song).run(float(sys.argv[3]))
    open(sys.argv[2], 'w').write('\n'.join(log) + '\n')


if __name__ == '__main__':
    main()
