#!/usr/bin/env python3
"""Object census of FF2 recordings: which object types, sub-types and AI states each area shows.

usage: m3_census.py objects <rom> <out.tsv> --later <dir>... --base <dir>...
       m3_census.py scripts <rom> <out.tsv> [areas, e.g. 0-22]
       m3_census.py cover <rom> <cover dir> <out prefix> [C source dir]
       m3_census.py checks <out.tsv> <frame_check report>...

cover: reads <cover dir>/*/cover_a<area>.tsv (tools/capture/census_cover.lua through
tools/capture/record_census_cover.sh): directories named base_seg* are the baseline (stage 1 as
checked; their areas 0-2 only), the others the later stages. Code is grouped by routine: the routine entries are every
JSL / JSR / JML target the executed code holds (decoded from the ROM at executed addresses) plus
the object descriptors' entries. Writes <out prefix>_routines.tsv (one row per routine with code
the baseline never ran: whether the whole routine is new or only paths in it, the instructions and
the byte span new, areas, first sighting, execution count, the objects it ran for, and the C
source files that cite the routine's entry address) and <out prefix>_blocks.tsv (each run of new
instructions).

Reads per-frame snapshots of FF2's object area ($1000-$1B71) from session.lua call recordings:
  - calls_80dad5.txt (once a game frame: the stage chain captures/stages_2p/seg*, the bonus runs)
  - calls_81824b.txt (every object's call: the checked recordings captures/rec2/objects60/*; the
    first call of each frame is taken as that frame's snapshot)
The area of each frame is $ADC6 from the recording's globals when recorded, else from the nearest
wram_*.bin / dumps/*.wram.

Output (tab-separated): one row per (set, area, object kind, type, descriptor, state, sub-state)
with the slot-frames, the first frame and its recording, and the sub-types (+04) seen. Players are
kind "player" (type = slot 0 / 1), enemy-area objects kind "obj". A state/sub pair of a later
recording is marked new when no --base recording holds the same descriptor in that pair.
"""
import glob
import os
import re
import sys
from collections import defaultdict

AREA_BASE = 0x1000
AREA_LEN = 0xB72


def rom_reader(path):
    rom = open(path, 'rb').read()

    def r8(a):
        return rom[((a >> 16) & 0x7F) * 0x8000 + (a & 0xFFFF) - 0x8000]

    def r16(a):
        return r8(a) | (r8(a + 1) << 8)
    return r8, r16


def parse_globals(spec):
    out, off = [], 0
    for a, l in re.findall(r'([0-9A-Fa-f]+):([0-9A-Fa-f]+)', spec):
        a, l = int(a, 16), int(l, 16)
        out.append((a, l, off))
        off += l
    return out


def gofs(ranges, addr):
    for a, l, off in ranges:
        if a <= addr < a + l:
            return off + addr - a
    return None


def frames_of(path):
    """Yield (frame, globals bytes, ranges) for the first C line of each frame."""
    ranges, slot_len = None, None
    last = None
    with open(path, 'r') as f:
        for line in f:
            if line[0] == '#':
                m = re.search(r'globals (\S*)', line)
                ranges = parse_globals(m.group(1)) if m else []
                continue
            if line[0] != 'C':
                continue
            sp = line.find(' ', 2)
            fr = int(line[2:sp])
            if fr == last:
                continue
            last = fr
            parts = line.split()
            if len(parts) < 9 or len(parts[8]) != 2 * sum(l for _, l, _ in ranges):
                continue                                  # a line cut short (the run was stopped)
            yield fr, bytes.fromhex(parts[8]), ranges


def area_of_dumps(d):
    """frame -> $ADC6 from the directory's work-RAM dumps (sorted list)."""
    out = []
    for p in glob.glob(os.path.join(d, 'wram_*.bin')) + glob.glob(os.path.join(d, 'dumps', '*.wram')):
        m = re.search(r'(\d+)\.(bin|wram)$', p)
        fr = int(m.group(1))
        with open(p, 'rb') as f:
            f.seek(0xADC6)
            out.append((fr, f.read(1)[0]))
    out.sort()
    return out


def objects_census(rom, out_path, later, base):
    r8, r16 = rom_reader(rom)
    desc_of = {t: r16(0x83DA3B + t * 2) for t in range(0x40)}
    rows = defaultdict(lambda: {'n': 0, 'first': None, 'rec': '', 'subs': set(), 'health': set()})
    base_pairs = set()
    for setname, dirs in (('base', base), ('later', later)):
        for d in dirs:
            calls = [p for p in (os.path.join(d, 'calls_80dad5.txt'), os.path.join(d, 'calls_81824b.txt')) if os.path.exists(p)]
            if not calls:
                continue
            dumps = None
            for fr, g, ranges in frames_of(calls[0]):
                ao = gofs(ranges, AREA_BASE)
                if ao is None:
                    continue
                area = None
                o6 = gofs(ranges, 0xADC6)
                if o6 is not None:
                    area = g[o6]
                else:
                    if dumps is None:
                        dumps = area_of_dumps(d)
                    best = None
                    for dfr, a in dumps:
                        if dfr <= fr:
                            best = a
                    area = best if best is not None else (dumps[0][1] if dumps else -1)
                obj = g[ao:ao + AREA_LEN]
                slots = [('player', i, i * 0xB8) for i in range(2)] + [('obj', i, 0x170 + i * 0xB7) for i in range(14)]
                for kind, i, o in slots:
                    if not obj[o] & 0x80:
                        continue
                    typ = obj[o + 3] if kind == 'obj' else i
                    desc = obj[o + 1] | (obj[o + 2] << 8)
                    st, sb = obj[o + 5], obj[o + 6]
                    key = (setname, area, kind, typ, desc, st, sb)
                    r = rows[key]
                    r['n'] += 1
                    if r['first'] is None:
                        r['first'] = fr
                        r['rec'] = os.path.relpath(d)
                    r['subs'].add(obj[o + 4])
                    if setname == 'base':
                        base_pairs.add((kind, desc if kind == 'obj' else i, st, sb))
    with open(out_path, 'w') as f:
        f.write('set\tarea\tkind\ttype\tdesc\tstd_desc\tstate\tsub\tslot_frames\tfirst_frame\trecording\tsubtypes\tnew\n')
        for key in sorted(rows, key=lambda k: (k[0], k[1], k[2], k[3], k[4], k[5], k[6])):
            setname, area, kind, typ, desc, st, sb = key
            r = rows[key]
            std = desc_of.get(typ, 0) if kind == 'obj' else 0
            new = ''
            if setname == 'later':
                new = '0' if (kind, desc if kind == 'obj' else typ, st, sb) in base_pairs else '1'
            f.write('%s\t%d\t%s\t%02x\t%04x\t%04x\t%02x\t%02x\t%d\t%d\t%s\t%s\t%s\n' % (
                setname, area, kind, typ, desc, std, st, sb, r['n'], r['first'], r['rec'],
                ','.join('%02x' % s for s in sorted(r['subs'])), new))


SCRIPT = 0x84C000
# bytes each level-script command takes ($82:974A by the high byte's low nibble; level.c's command())
def op_len(word, r16, cur):
    op, lo = (word >> 8) & 0x0F, word & 0xFF
    if op == 0x3:
        return 2 + (2 if lo else 0) + (2 if lo in (9, 10) else 0)
    return {0x0: 6, 0x4: 4, 0x6: 3, 0x7: 12, 0x8: 4, 0xB: 8, 0xC: 8}.get(op, 2)


def scripts_census(rom, out_path, areas):
    """Every command of each area's scenery, enemy and timed-wave scripts, statically from the ROM:
    one row per command (area, script, cursor, scroll threshold / wave delay before it, op, details)."""
    r8, r16 = rom_reader(rom)
    sw = lambda c: r16(SCRIPT + (c & 0xFFFF))
    sb = lambda c: r8(SCRIPT + (c & 0xFFFF))
    rows = []

    def walk(area, kind, cur, waves):
        thr, steps = 0, 0
        while steps < 2000:
            steps += 1
            word = sw(cur)
            if not word & 0x8000:
                thr = word
                cur += 2
                continue
            if word == 0xFFFF:
                rows.append((area, kind, cur, thr, 'end', ''))
                return
            op, lo = (word >> 8) & 0x0F, word & 0xFF
            d = ''
            if op == 0x0:
                d = 'layer %d x %04x y %04x' % (lo, sw(cur + 2), sw(cur + 4))
            elif op in (0x1, 0x2, 0x5, 0x9, 0xA, 0xD, 0xE, 0xF):
                d = '%02x' % lo
            elif op == 0x3:
                d = 'section %d' % lo
                if lo:
                    d += ' end %04x' % sw(cur + 2)
                if lo in (9, 10):
                    d += ' width %04x' % sw(cur + 4)
            elif op == 0x4:
                d = '%02x bytes %02x %02x' % (lo, sb(cur + 2), sb(cur + 3))
            elif op == 0x6:
                d = '%02x byte %02x' % (lo, sb(cur + 2))
            elif op == 0x7:
                d = '%02x words %s' % (lo, ' '.join('%04x' % sw(cur + 2 + 2 * k) for k in range(5)))
            elif op == 0x8:
                wv = sw(cur + 2)
                d = 'wave %04x' % wv
                waves.append(wv)
            elif op in (0xB, 0xC):
                b0, x, y, ty = sb(cur), sw(cur + 2), sw(cur + 4), sw(cur + 6)
                d = 'type %02x sub %02x x %03x y %03x games %02x sel %02x' % (
                    ty & 0xFF, ty >> 8, x & 0xFFF, y & 0xFFF, b0, ((x >> 8) & 0xF0) | ((y >> 12) & 0x0F))
            rows.append((area, kind, cur, thr, '%02x' % (0x80 | op), d))
            cur += op_len(word, r16, cur)
            if op == 0x8 and kind == 'wave':
                pass

    def walk_wave(area, cur):
        steps, delay = 0, 0
        while steps < 2000:
            steps += 1
            word = sw(cur)
            if not word & 0x8000:
                delay = word
                cur += 2
                continue
            if word == 0xFFFF:
                rows.append((area, 'wave', cur, delay, 'end', ''))
                return
            op, lo = (word >> 8) & 0x0F, word & 0xFF
            d = ''
            if op in (0xB, 0xC):
                b0, x, y, ty = sb(cur), sw(cur + 2), sw(cur + 4), sw(cur + 6)
                d = 'type %02x sub %02x x %03x y %03x games %02x sel %02x' % (
                    ty & 0xFF, ty >> 8, x & 0xFFF, y & 0xFFF, b0, ((x >> 8) & 0xF0) | ((y >> 12) & 0x0F))
            elif op == 0x3:
                d = 'section %d' % lo + (' end %04x' % sw(cur + 2) if lo else '')
            else:
                d = '%02x' % lo
            rows.append((area, 'wave', cur, delay, '%02x' % (0x80 | op), d))
            cur += op_len(word, r16, cur)

    for area in areas:
        al = 0x840000 | r16(SCRIPT + area * 8 + 4)      # the area list (a bank $84 address)
        n = r8(al)
        for k in range(n):
            hx = r16(al + 1 + k * 4)                      # header and enemy script: from $84:C000
            en = r16(al + 3 + k * 4)
            waves = []
            walk(area, 'scenery', hx + 10, waves)
            walk(area, 'enemies', en, waves)
            seen = set()
            for wv in waves:
                if wv not in seen:
                    seen.add(wv)
                    walk_wave(area, wv)
    with open(out_path, 'w') as f:
        f.write('area\tscript\tcursor\tthreshold\top\tdetail\n')
        for r in rows:
            f.write('%d\t%s\t%04x\t%04x\t%s\t%s\n' % r)


def c_citations(src_dir):
    """FF2 addresses cited in the C sources ($BB:AAAA or 0xBBAAAA), address -> set of files."""
    cites = defaultdict(set)
    for path in glob.glob(os.path.join(src_dir, '**', '*.[ch]'), recursive=True):
        text = open(path, errors='replace').read()
        rel = os.path.relpath(path, src_dir)
        for b, a in re.findall(r'\$([89][0-9A-Fa-f]):([0-9A-Fa-f]{4})', text):
            cites[int(b + a, 16)].add(rel)
        for v in re.findall(r'0x([89][0-9A-Fa-f][0-9A-Fa-f]{4})u?\b', text):
            cites[int(v, 16)].add(rel)
    return cites


def load_cover(path):
    out = {}
    with open(path) as f:
        f.readline()
        for line in f:
            p = line.rstrip('\n').split('\t')
            if len(p) < 3:
                continue
            out[int(p[0], 16)] = (int(p[1]), int(p[2]), p[3] if len(p) > 3 else '')
    return out


def cover_census(rom, cover_dir, prefix, src_dir):
    r8, r16 = rom_reader(rom)
    base, later = set(), {}
    for d in sorted(glob.glob(os.path.join(cover_dir, '*'))):
        name = os.path.basename(d)
        for p in glob.glob(os.path.join(d, 'cover_a*.tsv')):
            area = int(re.search(r'cover_a(\d+)', p).group(1))
            cov = load_cover(p)
            if name.startswith('base'):
                if area <= 2:                             # stage 1 alone (a base run may reach area 3)
                    base.update(cov)
                continue
            for a, (n, fr, tags) in cov.items():
                e = later.setdefault(a, {'n': 0, 'first': None, 'tags': set(), 'areas': set()})
                e['n'] += n
                e['areas'].add(area)
                if e['first'] is None or fr < e['first'][2]:
                    e['first'] = (area, name, fr)
                e['tags'].update(t for t in tags.split(',') if t)
    # routine entries: call / jump targets held by executed code, and the descriptors' entries
    entries = set()
    for a in set(base) | set(later):
        op = r8(a)
        if op == 0x22 or op == 0x5C:
            entries.add(r16(a + 1) | (r8(a + 3) << 16))
        elif op == 0x20:
            entries.add((a & 0xFF0000) | r16(a + 1))
    for t in range(0x40):
        d = 0x810000 | r16(0x83DA3B + t * 2)
        for k in range(10):
            e = 0x810000 | r16(d + 2 * k)
            entries.add(e)
            if r8(e) == 0x5C:
                entries.add(r16(e + 1) | (r8(e + 3) << 16))
    ent = sorted(entries)
    import bisect

    def routine_of(a):
        i = bisect.bisect_right(ent, a) - 1
        while i >= 0 and (ent[i] >> 16) != (a >> 16):
            i -= 1
        return ent[i] if i >= 0 else a & 0xFF0000
    cites = c_citations(src_dir) if src_dir else {}
    new = sorted(a for a in later if a not in base)
    blocks, cur = [], None
    for a in new:
        if cur and a - cur[-1] <= 6 and routine_of(a) == routine_of(cur[0]):
            cur.append(a)
        else:
            cur = [a]
            blocks.append(cur)
    routines = {}
    with open(prefix + '_blocks.tsv', 'w') as f:
        f.write('start\tend\tinstr\troutine\tareas\tfirst_area\tfirst_run\tfirst_frame\tmax_count\ttags\n')
        for b in blocks:
            rt = routine_of(b[0])
            areas = set().union(*(later[a]['areas'] for a in b))
            tags = set().union(*(later[a]['tags'] for a in b))
            first = min((later[a]['first'] for a in b), key=lambda x: x[2])
            mc = max(later[a]['n'] for a in b)
            f.write('%06x\t%06x\t%d\t%06x\t%s\t%d\t%s\t%d\t%d\t%s\n' % (
                b[0], b[-1], len(b), rt, ','.join(str(x) for x in sorted(areas)), first[0], first[1], first[2], mc,
                ','.join(sorted(tags))))
            r = routines.setdefault(rt, {'instr': 0, 'lo': b[0], 'hi': b[-1], 'areas': set(), 'tags': set(),
                                         'first': first, 'max': 0, 'blocks': 0})
            r['instr'] += len(b)
            r['lo'], r['hi'] = min(r['lo'], b[0]), max(r['hi'], b[-1])
            r['areas'] |= areas
            r['tags'] |= tags
            r['blocks'] += 1
            r['max'] = max(r['max'], mc)
            if first[2] < r['first'][2]:
                r['first'] = first
    with open(prefix + '_routines.tsv', 'w') as f:
        f.write('routine\tkind\tnew_instr\tspan_bytes\tblocks\tareas\tfirst_area\tfirst_run\tfirst_frame\tmax_count\ttags\tc_cites\n')
        for rt in sorted(routines):
            r = routines[rt]
            kind = 'new routine' if rt not in base else 'new paths'
            f.write('%06x\t%s\t%d\t%d\t%d\t%s\t%d\t%s\t%d\t%d\t%s\t%s\n' % (
                rt, kind, r['instr'], r['hi'] - r['lo'] + 3, r['blocks'], ','.join(str(x) for x in sorted(r['areas'])),
                r['first'][0], r['first'][1], r['first'][2], r['max'], ','.join(sorted(r['tags'])),
                ','.join(sorted(cites.get(rt, ())))))


def checks_census(out_path, reports):
    """frame_check reports (tools/harness/frame_check.c with its "by type" lines) summed: one row
    per report (calls, compared, matching, not ported) and one per (descriptor, state, sub-state,
    reason) over all reports, with the calls and the first report and frame."""
    rows, by = [], {}
    for rp in reports:
        name = os.path.splitext(os.path.basename(rp))[0]
        tot = None
        for line in open(rp, errors='replace'):
            m = re.match(r'(\d+) calls: (\d+) compared, (\d+) match \(([\d.]+)%\), (\d+) reached', line)
            if m:
                tot = tuple(int(m.group(k)) for k in (1, 2, 3, 5))
            m = re.match(r'  by type: descriptor (\w+) state \$(\w+) sub \$(\w+)  (.+?)\s+(\d+) calls, first frame (\d+)', line)
            if m:
                k = (m.group(1), m.group(2), m.group(3), m.group(4).strip())
                e = by.setdefault(k, [0, None])
                e[0] += int(m.group(5))
                f = (int(m.group(6)), name)
                if e[1] is None or f < e[1]:
                    e[1] = f
        rows.append((name, tot))
    with open(out_path, 'w') as f:
        f.write('report\tcalls\tcompared\tmatch\tnot_ported\n')
        for name, tot in rows:
            f.write('%s\t%s\n' % (name, '\t'.join(str(x) for x in tot) if tot else 'no result'))
        f.write('\ndescriptor\tstate\tsub\treason\tcalls\tfirst_frame\tfirst_report\n')
        for k in sorted(by):
            n, first = by[k]
            f.write('%s\t%s\t%s\t%s\t%d\t%d\t%s\n' % (k + (n, first[0], first[1])))


def main(argv):
    if len(argv) >= 4 and argv[1] == 'checks':
        checks_census(argv[2], argv[3:])
        return 0
    if len(argv) >= 5 and argv[1] == 'cover':
        cover_census(argv[2], argv[3], argv[4], argv[5] if len(argv) > 5 else None)
        return 0
    if len(argv) >= 4 and argv[1] == 'scripts':
        areas = list(range(0, 23))
        if len(argv) > 4:
            a, b = argv[4].split('-')
            areas = list(range(int(a), int(b) + 1))
        scripts_census(argv[2], argv[3], areas)
        return 0
    if len(argv) < 4 or argv[1] != 'objects':
        print(__doc__)
        return 1
    rom, out = argv[2], argv[3]
    later, base, cur = [], [], None
    for a in argv[4:]:
        if a == '--later':
            cur = later
        elif a == '--base':
            cur = base
        else:
            cur.append(a)
    objects_census(rom, out, later, base)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
