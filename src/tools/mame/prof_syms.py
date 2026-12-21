#!/usr/bin/env python3
"""Symbol table for tools/mame/sandbox.lua's profiler (PROF_SYMS).

usage: prof_syms.py <sandbox.elf> <sandbox.map> <out.tsv>

Writes one line per ROM symbol: start, end (exclusive, hex), kind (code or
data: inside an input .text section or not), group (the object file) and name.
"""
import re
import subprocess
import sys

elf, mapf, out = sys.argv[1:4]
secs = []                     # (start, end, kind, group)
pend = None
for line in open(mapf):
    m = re.match(r'^ (\.text\S*|\.rodata\S*|\.data\S*)\s*(0x[0-9a-f]+)?\s*(0x[0-9a-f]+)?\s*(\S+\.o)?\s*$', line)
    if m and m.group(2) is None:
        pend = m.group(1)
        continue
    if pend and not m:
        m2 = re.match(r'^\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+(\S+\.o)\s*$', line)
        if m2:
            m = re.match(r'^ (\S+)\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+(\S+\.o)', ' %s %s %s %s' % (pend, m2.group(1), m2.group(2), m2.group(3)))
        pend = None
    if not m or m.group(4) is None:
        continue
    start, size = int(m.group(2), 16), int(m.group(3), 16)
    if size == 0 or start >= 0x100000:
        continue
    grp = m.group(4).rsplit('/', 1)[-1].replace('.o', '')
    kind = 'code' if m.group(1).startswith('.text') else 'data'
    if grp in ('assets', 'data', 'hud_assets'):
        kind = 'data'
    secs.append((start, start + size, kind, grp))
secs.sort()

syms = []
for line in subprocess.run(['m68k-linux-gnu-nm', '-n', elf], capture_output=True, text=True, check=True).stdout.splitlines():
    p = line.split()
    if len(p) != 3 or p[1] in 'aAbBdDuUwW':
        continue
    a = int(p[0], 16)
    if a < 0x100000:
        syms.append((a, re.sub(r'\.lto_priv\.\d+$', '', p[2])))   # (LTO's renamed statics: wait_vblank, the idle loop, by name)
syms.sort()


def section_of(a):
    for s in secs:
        if s[0] <= a < s[1]:
            return s
    return None


rows = []
for i, (a, name) in enumerate(syms):
    s = section_of(a)
    if not s:
        continue
    end = s[1]
    if i + 1 < len(syms) and syms[i + 1][0] < end:
        end = syms[i + 1][0]
    if end > a:
        rows.append((a, end, s[2], s[3], name))
# section parts before their first symbol
for s in secs:
    if not any(r[0] == s[0] for r in rows):
        first = min([r[0] for r in rows if s[0] < r[0] < s[1]] or [s[1]])
        rows.append((s[0], first, s[2], s[3], s[3] + '_' + s[2]))
rows.sort()
with open(out, 'w') as f:
    for r in rows:
        f.write('%x\t%x\t%s\t%s\t%s\n' % r)
print('%d symbols, %d sections -> %s' % (len(rows), len(secs), out))
