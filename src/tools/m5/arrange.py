#!/usr/bin/env python3
"""Arranges a decoded FF2 song (tools/m5/capsnes_seq.py JSON) for the CPS-1 sound board and
writes the milestone 5 driver's song data (song.json, packed into the ROM by
tools/m5/rompack.py) plus a MIDI of the arrangement.

An arrangement (tools/m5/arr_*.py) defines:
  PATCHES   name -> YM2151 voice (patch())
  CHANNELS  list of output channels, each a dict:
     FM : {'type': 'fm', 'hw': 0-7, 'src': SNES voice or list, 'patch': name or {prog: name},
           'delay': ticks (an echo copy; the loop's tail wraps to its start),
           'transpose': semitones, 'att': base attenuation (TL steps of 0.75 dB),
           'kf': detune in 1/64 semitone (0-63), 'porta': False to ignore the SNES portamento,
           'keep': f(note) -> bool,
           'gate': f(note) -> gate ticks (optional), 'octave_fold': (lo, hi) keeps keys in range}
           (vibrato and tremolo depth come with the patch: its pms/ams)
     OKI: {'type': 'oki', 'hw': 0-3, 'src': [voices], 'map': f(note) -> (kit name, att) or None}
           (kit name 'auto': the kit's phrase for the note's program and key, with the
           attenuation that restores its level, from kit_meta.json; tools/m5/oki_conv.py)
  INIT      list of (reg, value) written at song start (LFO, noise)
  PITCH     {prog: semitone offset} from driver key to sounding MIDI note (from tools/m5/pitch.py)
  VOLUME    'follow' to map the SNES voice volume to attenuation, or 'fixed'

usage: arrange.py <song.json> <arr.py> <out dir> [--kit kit.json]
"""
import importlib.util
import json
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import oki_conv as oc  # noqa: E402

CODES = [0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14]
# MSM6295 attenuation: the datasheet defines 0-8 (0 to -24 dB, about 3 dB steps); 9-15 are
# undefined on the chip (MAME plays them silent), so the arranger never writes them
OKI_ATT_MAX = 8
CARRIERS = {0: {3}, 1: {3}, 2: {3}, 3: {3}, 4: {2, 3}, 5: {1, 2, 3}, 6: {1, 2, 3}, 7: {0, 1, 2, 3}}


def op(ar=31, d1r=0, d2r=0, rr=7, d1l=0, tl=0, mul=1, dt1=0, dt2=0, ks=0, ame=0):
    return dict(ar=ar, d1r=d1r, d2r=d2r, rr=rr, d1l=d1l, tl=tl, mul=mul, dt1=dt1, dt2=dt2, ks=ks,
                ame=ame)


def patch(con, fb, m1, m2, c1, c2, pms=0, ams=0):
    """Operators given in register order: M1, M2, C1, C2."""
    return dict(con=con, fb=fb, ops=[m1, m2, c1, c2], pms=pms, ams=ams)


def patch_bytes(p):
    ops = p['ops']
    mask = 0
    for i in CARRIERS[p['con']]:
        mask |= 1 << i
    regs = []
    regs += [((o['dt1'] & 7) << 4) | (o['mul'] & 15) for o in ops]
    regs += [o['tl'] & 127 for o in ops]
    regs += [((o['ks'] & 3) << 6) | (o['ar'] & 31) for o in ops]
    regs += [((o['ame'] & 1) << 7) | (o['d1r'] & 31) for o in ops]
    regs += [((o['dt2'] & 3) << 6) | (o['d2r'] & 31) for o in ops]
    regs += [((o['d1l'] & 15) << 4) | (o['rr'] & 15) for o in ops]
    return bytes([((p['fb'] & 7) << 3) | (p['con'] & 7), mask] + regs +
                 [((p['pms'] & 7) << 4) | (p['ams'] & 3)])


def note_of(m):
    """Driver note byte: semitones above C#0 (MIDI 13), folded by octaves into 0-95."""
    n = int(round(m)) - 13
    while n < 0:
        n += 12
    while n > 95:
        n -= 12
    return n


def ln(v):
    if v < 0x80:
        return bytes([v])
    if v >= 0x8000:
        raise ValueError('length too long')
    return bytes([0x80 | (v >> 8), v & 255])


def unrolled(track, horizon):
    """The voice's events over [0, horizon): the loop body repeats with its period."""
    ev = [e for e in track['events'] if e['k'] not in ('loop', 'end')]
    lt, et = track['loop_tick'], track['end_tick']
    out = list(ev)
    if lt is not None and et > lt:
        body = [e for e in ev if e['t'] >= lt]
        if (horizon - lt) // (et - lt) > 4096:
            raise ValueError('unrolled: horizon too far (pass the song end as the horizon)')
        k = 1
        while lt + k * (et - lt) < horizon:
            out += [dict(e, t=e['t'] + k * (et - lt)) for e in body]
            k += 1
    return [e for e in out if e['t'] < horizon]


def global_transpose(song, horizon=1 << 30):
    """The song's global transpose ($0A, any voice; applies to every voice from its tick on) as
    sorted (tick, semitones)."""
    return sorted({(e['t'], e['v']) for tr in song['tracks'] if tr
                   for e in unrolled(tr, horizon) if e['k'] == 'gtrans'})


def notes_of(track, pitch, transpose=0, horizon=1 << 30, gtrans=()):
    """Flattens a decoded voice into notes with state (program, volume, slur, etc.). gtrans:
    the song's global transpose (global_transpose), added to the sounding note (midi), not to
    the decoded key."""
    out = []
    prog, vol, trans, porta, rel = None, 1.0, 0, 0, None
    gi, gv = 0, 0
    for e in unrolled(track, horizon):
        while gi < len(gtrans) and gtrans[gi][0] <= e['t']:
            gv = gtrans[gi][1]
            gi += 1
        k = e['k']
        if k == 'porta':
            porta = ((2 * e['v']) & 255) >> 2
        elif k == 'prog':
            prog = e['v']
        elif k == 'vol':
            vol = e['amp']
        elif k == 'trans':
            trans = e['v']
        elif k == 'release':
            rel = e['v']
        elif k == 'note':
            m = e['key'] + trans + gv + pitch.get(prog, 0) + transpose
            out.append(dict(t=e['t'], len=e['len'], gate=e['gate'], slur=e['slur'], prog=prog,
                            vol=vol, key=e['key'], dkey=e['key'] + trans + gv, midi=m, porta=porta,
                            rel=rel))
    return out


def tempo_events(song, loop_t, end_t):
    ev = {}
    for tr in song['tracks']:
        if tr:
            for e in unrolled(tr, end_t):
                if e['k'] == 'tempo':
                    ev[e['t']] = e['v']
    ev = sorted(ev.items())
    if loop_t is not None and loop_t not in dict(ev):
        cur = [v for t, v in ev if t < loop_t]
        if cur:
            ev.append((loop_t, cur[-1]))
            ev.sort()
    return ev


def song_span(song):
    """(loop tick, end tick) common to all voices: the latest loop start plus the period."""
    loops = [(tr['loop_tick'], tr['end_tick']) for tr in song['tracks'] if tr and tr['events']]
    per = {e - l for l, e in loops if l is not None}
    if len(per) > 1:
        print('warning: loop periods differ:', per)
    if not per:
        return None, max(e for _, e in loops)
    lt = max(l for l, _ in loops if l is not None)
    return lt, lt + max(per)


def stream_fm(ch, notes, patches, loop_t, end_t, tempos=None):
    b = bytearray()
    t = 0
    cur_patch = cur_att = cur_slur = cur_porta = None
    prev_slur = False
    looped = False
    pend_tempo = list(tempos or [])

    def emit_rest(upto):
        nonlocal t
        while t < upto:
            # split at the loop point
            stop = upto
            if not looped and t < loop_t < upto:
                stop = loop_t
            for tt, _ in pend_tempo:
                if t < tt < stop:
                    stop = tt
            b.extend(b'\x80' + ln(stop - t))
            t = stop
            at_marks()

    def at_marks():
        nonlocal looped
        if not looped and t == loop_t:
            b.append(0x86)
            looped = True
        while pend_tempo and pend_tempo[0][0] <= t:
            b.extend(b'\x83' + struct.pack('>H', pend_tempo.pop(0)[1]))

    at_marks()
    for n in notes:
        if n['t'] < t:
            continue
        emit_rest(n['t'])
        p = n['patch']
        if p != cur_patch:
            b.extend(bytes([0x81, patches.index(p)]))
            cur_patch = p
        a = n['att']
        if a != cur_att:
            b.extend(bytes([0x82, a]))
            cur_att = a
        pv = n.get('porta', 0)
        if pv != cur_porta and (pv or cur_porta is not None):
            b.extend(bytes([0x8C, pv]))
            cur_porta = pv
        s = 1 if prev_slur else 0
        if s != cur_slur:
            b.extend(bytes([0x84, s]))
            cur_slur = s
        ln_ = n['len']
        stop = n['t'] + ln_
        nxt = []
        if not looped and n['t'] < loop_t < stop:
            nxt.append(loop_t)
        for tt, _ in pend_tempo:
            if n['t'] < tt < stop:
                nxt.append(tt)
        nxt.append(end_t)
        cut = min(x for x in nxt)
        if cut < stop:
            ln_ = cut - n['t']
        g = 0 if (n['slur'] or n['gate'] >= n['len']) else n['gate']
        b.extend(bytes([note_of(n['midi'])]) + ln(ln_) + ln(g))
        t = n['t'] + ln_
        prev_slur = n['slur']
        at_marks()
        if t < stop and t < end_t:
            # the note goes on past a mark: wait without a key-off ($8B)
            b.extend(b'\x8b' + ln(min(stop, end_t) - t))
            t = min(stop, end_t)
            at_marks()
    emit_rest(end_t)
    b.append(0x87)
    return bytes(b)


def cymbal_wins(hits, progs, kit_meta, tempos):
    """On an OKI channel shared by several SNES voices: a hit of another voice that falls while
    a cymbal (programs `progs`) still sounds is left out, so the cymbal keeps its tail (the
    cymbal's own voice still cuts it, as on the SNES)."""
    tps = 62.5 * (tempos[0][1] if tempos else 0x200) / 256
    out, until, holder = [], -1, None
    for h in sorted(hits, key=lambda h: h['t']):
        if h['v'] != holder and h['t'] < until:
            continue
        out.append(h)
        if h['prog'] in progs:
            until, holder = h['t'] + kit_meta['phrases'][h['name']]['secs'] * tps, h['v']
        elif h['v'] == holder:
            until, holder = -1, None
    return out


def stream_oki(hits, loop_t, end_t):
    b = bytearray()
    t = 0
    cur_att = None
    looped = False

    def mark():
        nonlocal looped
        if not looped and t == loop_t:
            b.append(0x86)
            looped = True

    def rest(upto):
        nonlocal t
        while t < upto:
            stop = upto
            if not looped and t < loop_t < upto:
                stop = loop_t
            b.extend(b'\x80' + ln(stop - t))
            t = stop
            mark()

    mark()
    hits = sorted(hits, key=lambda h: h['t'])
    for i, h in enumerate(hits):
        if h['t'] < t:
            continue
        rest(h['t'])
        if h['att'] != cur_att:
            b.extend(bytes([0x82, h['att']]))
            cur_att = h['att']
        nt = hits[i + 1]['t'] if i + 1 < len(hits) else end_t
        if not looped and h['t'] < loop_t < nt:
            nt = loop_t
        nt = min(nt, end_t)
        b.extend(bytes([h['phrase']]) + ln(max(1, nt - h['t'])))
        t = max(t + 1, nt) if nt > h['t'] else t
        t = nt
        mark()
    rest(end_t)
    b.append(0x87)
    return bytes(b)


def vol_att(amp):
    if amp <= 0.001:
        return 127
    return int(round(-20 * math.log10(amp) / 0.75))


def build(song, arr, kit, kit_meta=None):
    loop_t, end_t = song_span(song)
    tempos = tempo_events(song, loop_t, end_t)
    if loop_t is None:
        loop_t = end_t + 1
    gtrans = global_transpose(song, end_t)
    pnames = list(arr.PATCHES)
    patches = [patch_bytes(arr.PATCHES[n]) for n in pnames]
    pitch = {int(k): v for k, v in getattr(arr, 'PITCH', {}).items()}
    chans = []
    midi_tracks = []
    first_fm = True
    for spec in arr.CHANNELS:
        if spec['type'] == 'fm':
            srcs = spec['src'] if isinstance(spec['src'], list) else [spec['src']]
            d = spec.get('delay', 0)
            ns = []
            for v in srcs:
                ns += notes_of(song['tracks'][v], pitch, spec.get('transpose', 0), end_t + d, gtrans)
            if d:
                per = end_t - loop_t
                moved = []
                for n in ns:
                    t = n['t'] + d
                    if t >= end_t:
                        t -= per
                        if t < loop_t:
                            continue
                    elif loop_t <= t < loop_t + d and end_t - per == loop_t and loop_t + d <= end_t:
                        # replaced by the wrapped tail of the loop (heard on every later pass)
                        if any(m['t'] + d - per == t for m in ns):
                            continue
                    moved.append(dict(n, t=t))
                ns = moved
            ns.sort(key=lambda n: n['t'])
            for a_, b_ in zip(ns, ns[1:]):
                if a_['t'] + a_['len'] > b_['t']:
                    a_['len'] = max(1, b_['t'] - a_['t'])
                    a_['gate'] = min(a_['gate'], a_['len'])
            keep = spec.get('keep')
            out = []
            for n in ns:
                if keep and not keep(n):
                    continue
                pt = spec['patch']
                if isinstance(pt, dict):
                    pt = pt.get(n['prog'], pt.get('default'))
                if pt is None:
                    continue
                n = dict(n, patch=pt)
                fold = spec.get('octave_fold')
                if fold:
                    while n['midi'] < fold[0]:
                        n['midi'] += 12
                    while n['midi'] > fold[1]:
                        n['midi'] -= 12
                base = spec.get('att', 0)
                va = vol_att(n['vol']) if getattr(arr, 'VOLUME', 'follow') == 'follow' else 0
                # per-program offset (tools/m5/prog_att.py), so programs keep FF2's balance
                pa = getattr(arr, 'PROG_ATT', {}).get(n['prog'], 0)
                n['att'] = max(0, min(127, base + va + pa))
                if spec.get('gate'):
                    n['gate'] = spec['gate'](n)
                out.append(n)
            if not spec.get('porta', True):
                for n in out:
                    n['porta'] = 0
            data = stream_fm(spec['hw'], out, pnames, loop_t, end_t, tempos if first_fm else None)
            if spec.get('kf'):
                data = bytes([0x85, spec['kf']]) + data
            first_fm = False
            chans.append((1, spec['hw'], data))
            midi_tracks.append(out)
        else:
            hits = []
            for v in spec['src']:
                for n in notes_of(song['tracks'][v], {}, 0, end_t, gtrans):
                    r = spec['map'](dict(n, src=v))
                    if r is None:
                        continue
                    name, att = r
                    if name == 'auto':
                        # the kit's own phrase for this program and key (tools/m5/oki_conv.py)
                        gate_s = n['gate'] * 256 / (62.5 * (tempos[0][1] if tempos else 0x200))
                        # at the key FF2 sounds (the voice's and the song's transpose: oki_conv.scan)
                        name = oc.phrase_for(kit_meta, n['prog'], n['dkey'], gate_s, n['rel'])
                        if name is None:
                            continue
                        att += oc.phrase_att(kit_meta, name)
                    va = vol_att(n['vol']) // 4 if getattr(arr, 'VOLUME', 'follow') == 'follow' else 0
                    hits.append(dict(t=n['t'], phrase=kit[name], att=max(0, min(OKI_ATT_MAX, att + va)),
                                     midi=36, len=n['len'], gate=n['len'], v=v, prog=n['prog'], name=name))
            if spec.get('cymbal_wins'):
                hits = cymbal_wins(hits, spec['cymbal_wins'], kit_meta, tempos)
            chans.append((2, spec['hw'], stream_oki(hits, loop_t, end_t)))
            midi_tracks.append(hits)
    return dict(patches=patches, pnames=pnames, chans=chans, tempo=tempos[0][1] if tempos else 0x1000,
                init=list(getattr(arr, 'INIT', [])), loop_t=loop_t, end_t=end_t,
                midi_tracks=midi_tracks, tempos=tempos)


def song_record(res):
    """The song as tools/m5/rompack.py takes it (song.json / an entry of songs.json)."""
    return {'patches': [p.hex() for p in res['patches']], 'pnames': res['pnames'],
            'init': res['init'], 'tempo': res['tempo'],
            'chans': [(t, h, d.hex()) for t, h, d in res['chans']]}


def write_midi(res, path):
    def vlq(n):
        b = [n & 0x7f]
        n >>= 7
        while n:
            b.append(0x80 | (n & 0x7f))
            n >>= 7
        return bytes(reversed(b))
    chunks = [[(t, b'\xff\x51\x03' + int(60e6 / (62.5 * v / 256 * 60 / 48)).to_bytes(3, 'big'))
               for t, v in res['tempos']]]
    for ch, tr in enumerate(res['midi_tracks']):
        mc = 9 if res['chans'][ch][0] == 2 else ch
        ev = []
        for n in tr:
            m = n['midi'] if mc != 9 else 35 + n['phrase']
            g = n['gate'] if n.get('gate') else n['len']
            ev.append((n['t'], 1, bytes([0x90 | mc, m & 127, 100])))
            ev.append((n['t'] + max(1, g), 0, bytes([0x80 | mc, m & 127, 0])))
        ev.sort(key=lambda x: (x[0], x[1]))
        chunks.append([(t, d) for t, _, d in ev])
    with open(path, 'wb') as f:
        f.write(b'MThd' + struct.pack('>IHHH', 6, 1, len(chunks), 48))
        for c in chunks:
            body, last = b'', 0
            for t, d in c:
                body += vlq(t - last) + d
                last = t
            body += b'\x00\xff\x2f\x00'
            f.write(b'MTrk' + struct.pack('>I', len(body)) + body)


def main():
    a = sys.argv[1:]
    song = json.load(open(a[0]))
    spec = importlib.util.spec_from_file_location('arr', a[1])
    arr = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(arr)
    out = a[2]
    kit, kit_meta = {}, None
    if '--kit' in a:
        kp = a[a.index('--kit') + 1]
        kit = json.load(open(kp))
        mp = os.path.join(os.path.dirname(kp), 'kit_meta.json')
        if os.path.exists(mp):
            kit_meta = json.load(open(mp))
    os.makedirs(out, exist_ok=True)
    if hasattr(arr, 'make'):
        arr = arr.make(song)
    res = build(song, arr, kit, kit_meta)
    write_midi(res, os.path.join(out, 'arrangement.mid'))
    json.dump(song_record(res), open(os.path.join(out, 'song.json'), 'w'))
    tot = sum(len(d) for _, _, d in res['chans'])
    print(f"loop {res['loop_t']} end {res['end_t']} tempo {res['tempo']:04X} "
          f"stream bytes {tot} channels {len(res['chans'])}")


if __name__ == '__main__':
    main()
