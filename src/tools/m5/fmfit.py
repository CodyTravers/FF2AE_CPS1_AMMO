#!/usr/bin/env python3
"""Fits a YM2151 patch to each of FF2's pitched instruments (milestone 5, step 3).

Target: the instrument alone as the S-DSP plays it (tools/m5/snes_dsp.py), at three keys from
its song use (10th, 50th, 90th percentile), with a gate from its use (90th percentile, 0.3 to
0.8 s) and its usual release, then 0.3 s of tail. Candidates: rendered on ymfm by
out/m5/bin/ymnote (tools/m5/render/ymnote.cpp), written as the driver writes a patch, at the
sounding note (driver key + the sample's octave offset, tools/m5/pitch.py).

Cost per note: timbre = half of (a) harmonic levels 1..H below 8 kHz (H <= 40; dB under the
frame's strongest, floor -45 dB, weight 1/sqrt(h), at 15 ms, 60 ms, 150 ms and 80% of the gate)
plus (b) the band balance, third octaves 100 Hz-13 kHz and one band to 28 kHz (dB under the
total, floor -50 dB; the first 100 ms and the rest of the gate), which catches energy above
the harmonics fitted;
plus half the envelope distance (10 ms RMS in dB under the peak, floor -50 dB, whole note). Search: random
patches (all connections, feedback, multiples, levels, envelopes), then mutation hill-climbing
from the best few; seeded, so a run repeats.

--gme: the target notes are rendered by libgme (the real S-DSP emulation) from a test .spc
(tools/m5/spc_notes.py), not by the S-DSP model (program 10's short loop decodes differently in
the model: docs/m5_sound.md step 4b). --set E: the ARAM with voice set E loaded
(snes_dsp.voice_set; program 38 is set 21's looped sound). --low: the band balance starts at
25 Hz instead of 100 Hz (BANDS_LOW), so a bass's fundamental is fitted too.

--sfx N: the target notes from effect N's notes of the program (sfx_targets), for a patch of
that effect alone (<out>/<prog>_fx<N>.json, exported as fx<N>_<prog> by tools/m5/fit_export.py);
--offset X: the sounding offset (semitones from the driver key to the fitted note) instead of
sounding_offset's; --wide: random patches draw every operator's MUL from 0-15, so a partial
far above the fitted note (program 9's loop: its 10th harmonic) can be reached; --cons C,...:
only these connections (e.g. 4,5,6,7: two to four carriers, a louder voice at carrier TL 0).

usage: fmfit.py <rom.sfc> <out dir> [prog,...] [--evals N] [--compare name:prog,...] [--seed S]
                [--gme] [--set E] [--low] [--sfx N] [--offset X] [--wide] [--cons C,...]
       writes <out>/<prog>.json (patch, cost, notes), <prog>_snes.wav, <prog>_fm.wav, fit.log;
       an existing <prog>.json with a lower cost is kept (a rerun with another --seed is a
       restart of the search)
"""
import collections
import json
import math
import os
import subprocess
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arrange as ar  # noqa: E402
import capsnes_seq as cs  # noqa: E402
import oki_conv as oc  # noqa: E402
import pitch as pt  # noqa: E402
import snes_dsp as sd  # noqa: E402

YMNOTE = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'out', 'm5', 'bin', 'ymnote')
YSR = 3579545 / 64
PITCHED = (9, 10, 12, 14, 15, 16, 17, 18, 19, 20, 26, 28, 29, 30, 31, 32, 34)
TAIL = 0.3
FLOOR_H, FLOOR_E = -45.0, -50.0
# programs heard only in effects (now FM sequences): their keys and gates from the effects
SFX_ONLY = (8, 10, 14, 38)


# samples whose loop holds many periods (the loop's autocorrelation finds the loop length, not
# the period): the sounding offset read from libgme renders of the notes instead (harmonic
# spacing): program 8's sample (srcn 8) about 78 Hz at key 55 (196 Hz), -16 semitones; set 21's
# program 38 (srcn $26) harmonics of 110 Hz at key 45 (A2), 0; program 9's sample (srcn 9): its
# 64-sample loop holds 10 cycles of the partial that sounds (loop spectrum: harmonic 10 at 0 dB,
# 2 at -13 dB, the rest under -20 dB; the autocorrelation found a 2-cycle period, +12), the loop
# rate being key -0.06: +39.8 (key 77: 6.97 kHz on libgme)
SOUNDING_BY_SRCN = {0x08: -16.0, 0x09: 39.8, 0x26: 0.0}


def sounding_offset(ram, ins):
    if ins.get('srcn') in SOUNDING_BY_SRCN:
        return SOUNDING_BY_SRCN[ins['srcn']]
    pcm, _ = cs.brr_decode(ram, ins['sample'])
    li = (ins['loop'] - ins['sample']) // 9 * 16
    f0 = pt.f0_of(pcm, li)
    ratio = ins['pitch_scale'] / 256 * 0x10B0 / 4096
    return 69 - 96 + 12 * math.log2(f0 * ratio / 440)


def targets(ram, ins, sc, prog):
    src = sc['sfx'] if prog in SFX_ONLY else sc['songs']
    us = [n for ns in src.values() for n in ns if n['prog'] == prog]
    keys = sorted(n['key'] for n in us)
    gates = sorted(n['gate'] for n in us)
    rel = collections.Counter(n['rel'] for n in us).most_common(1)[0][0]
    if rel is None:
        rel = 31    # no release command: the driver's default (snes_dsp.py)
    gate = min(0.8, max(0.3, gates[9 * len(gates) // 10]))
    ks = sorted({keys[len(keys) // 10], keys[len(keys) // 2], keys[9 * len(keys) // 10]})
    off = sounding_offset(ram, ins[prog])
    return [dict(key=k, midi=k + off, gate=gate, rel=rel) for k in ks], round(off, 2)


# --sfx: an effect's notes are a few ms of gate, then they ring in their release until the next
# key-on; the targets hold SFX_GATE so the harmonic times (15 ms, 60 ms, 80% of the gate) see
# the sound, and the effect's own release time goes to the carriers afterwards (sfxtable.fx_patch)
SFX_GATE = 0.1


def sfx_targets(ram, ins, sc, prog, n, off=None):
    us = [x for x in sc['sfx'][n] if x['prog'] == prog]
    keys = sorted(x['key'] for x in us)
    rel = collections.Counter(x['rel'] for x in us).most_common(1)[0][0]
    if rel is None:
        rel = 31
    ks = sorted({keys[len(keys) // 10], keys[len(keys) // 2], keys[9 * len(keys) // 10]})
    if off is None:
        off = sounding_offset(ram, ins[prog])
    return [dict(key=k, midi=k + off, gate=SFX_GATE, rel=rel) for k in ks], round(off, 2)


def env_db(y, sr, n_out):
    h = int(sr * 0.01)
    n = len(y) // h
    e = np.sqrt(np.mean(y[:n * h].reshape(n, h) ** 2, axis=1)) if n else np.zeros(0)
    e = np.pad(e, (0, max(0, n_out - len(e))))[:n_out]
    return np.maximum(FLOOR_E, 20 * np.log10(e / (e.max() + 1e-12) + 1e-12))


def harm_db(y, sr, f0, t, H):
    win = max(0.046, 4 / f0)
    a = int(max(0, t - win / 2) * sr)
    seg = y[a:a + int(win * sr)]
    if len(seg) < 16:
        return np.full(H, FLOOR_H)
    nfft = 1 << int(math.ceil(math.log2(len(seg) * 4)))
    X = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), nfft))
    hz = sr / nfft
    out = np.empty(H)
    for h in range(1, H + 1):
        c = h * f0 / hz
        lo, hi = int(max(0, c - f0 / 4 / hz)), int(c + f0 / 4 / hz) + 1
        out[h - 1] = X[lo:hi].max() if hi > lo and lo < len(X) else 0
    return np.maximum(FLOOR_H, 20 * np.log10(out / (out.max() + 1e-12) + 1e-12))


# third-octave edges from 100 Hz to 13 kHz, then one band to 28 kHz (the S-DSP output ends at
# 16 kHz; anything the YM2151 puts above it counts against the patch)
BANDS = np.concatenate([100 * 2 ** (np.arange(0, 22) / 3), [28000.0]])
# --low: third octaves from 25 Hz, so a bass's fundamental (keys 27-43: 39-98 Hz) counts in the
# band balance (with BANDS from 100 Hz only the harmonic levels see it)
BANDS_LOW = np.concatenate([25 * 2 ** (np.arange(0, 6) / 3), BANDS])


def band_db(y, sr, t0, t1):
    """Energy per band (BANDS), dB under the total, floor -50 dB."""
    seg = y[int(t0 * sr):int(t1 * sr)]
    if len(seg) < 64:
        return np.full(len(BANDS) - 1, FLOOR_E)
    X = np.abs(np.fft.rfft(seg * np.hanning(len(seg)))) ** 2
    f = np.fft.rfftfreq(len(seg), 1 / sr)
    e = np.array([X[(f >= a) & (f < b)].sum() for a, b in zip(BANDS, BANDS[1:])])
    return np.maximum(FLOOR_E, 10 * np.log10(e / (e.sum() + 1e-20) + 1e-20))


def features(y, sr, note):
    f0 = 440 * 2 ** ((note['midi'] - 69) / 12)
    H = int(max(1, min(40, 8000 // f0)))
    n_env = int((note['gate'] + TAIL) / 0.01)
    times = [t for t in (0.015, 0.06, 0.15, 0.8 * note['gate']) if t < note['gate']]
    bands = np.array([band_db(y, sr, 0.0, 0.1), band_db(y, sr, 0.1, note['gate'])])
    return env_db(y, sr, n_env), np.array([harm_db(y, sr, f0, t, H) for t in times]), H, bands


def cost(ft, fc):
    """timbre (harmonics and third-octave band balance) + half the envelope distance."""
    (et, ht, H, bt), (ec, hc, _, bc) = ft, fc
    w = 1 / np.sqrt(np.arange(1, H + 1))
    harm = float(np.mean(np.abs(ht - hc) @ w / w.sum()))
    band = float(np.mean(np.abs(bt - bc)))
    timbre = 0.5 * harm + band
    env = float(np.mean(np.abs(et - ec)))
    return timbre + 0.5 * env, timbre, env


# ---- patch representation ----
OPKEYS = ('mul', 'dt1', 'tl', 'ar', 'd1r', 'd1l', 'd2r', 'rr', 'ks')
LIM = dict(mul=15, dt1=7, tl=90, ar=31, d1r=31, d1l=15, d2r=31, rr=15, ks=3, con=7, fb=7)


def carriers(con):
    return ar.CARRIERS[con]


def to_bytes(p):
    ops = [ar.op(**{k: o[k] for k in OPKEYS}) for o in p['ops']]
    return ar.patch_bytes(ar.patch(p['con'], p['fb'], *ops))


def normalize(p):
    cs_ = carriers(p['con'])
    m = min(p['ops'][i]['tl'] for i in cs_)
    for i in cs_:
        p['ops'][i]['tl'] -= m
    for o in p['ops']:
        for k in OPKEYS:
            o[k] = int(max(0, min(LIM[k], o[k])))
    return p


WIDE = False         # --wide: MUL 0-15 on every operator
CONS = None          # --cons: the connections a patch may use (None: all eight)


def random_patch(rng):
    con = int(rng.choice(CONS)) if CONS else int(rng.choice(8, p=[.2, .1, .1, .1, .2, .15, .1, .05]))
    cs_ = carriers(con)
    ops = []
    for i in range(4):
        car = i in cs_
        ops.append(dict(
            mul=int(rng.integers(0, 16)) if WIDE else
            int(rng.choice([1, 1, 1, 2, 2, 3, 4, 0, 5, 6, 7] if not car else [1, 1, 1, 1, 2, 2, 0, 3])),
            dt1=int(rng.choice([0, 0, 1, 2, 3, 5, 6, 7])),
            tl=int(rng.integers(0, 20) if car else rng.integers(10, 60)),
            ar=int(rng.integers(20, 32)), d1r=int(rng.integers(0, 20)), d1l=int(rng.integers(0, 12)),
            d2r=int(rng.integers(0, 12)), rr=int(rng.integers(4, 13)), ks=int(rng.integers(0, 2))))
    return normalize(dict(con=con, fb=int(rng.integers(0, 8)), ops=ops))


def mutate(p, rng):
    q = json.loads(json.dumps(p))
    for _ in range(int(rng.integers(1, 4))):
        r = rng.random()
        if r < 0.05:
            q['con'] = int(rng.choice(CONS)) if CONS else int(rng.integers(0, 8))
        elif r < 0.15:
            q['fb'] += int(rng.choice([-1, 1]))
        else:
            o = q['ops'][int(rng.integers(0, 4))]
            k = OPKEYS[int(rng.integers(0, len(OPKEYS)))]
            step = {'tl': 6, 'mul': 1, 'dt1': 2}.get(k, 3)
            o[k] += int(rng.integers(-step, step + 1)) or 1
    q['fb'] = max(0, min(7, q['fb']))
    return normalize(q)


def render_fm(patches, notes):
    """All (patch, note) pairs in one ymnote run; returns arrays per patch per note."""
    lines = []
    for p in patches:
        h = to_bytes(p).hex()
        for nt in notes:
            lines.append(f"{h} {nt['midi']:.3f} {nt['gate']:.3f} {nt['gate'] + TAIL:.3f}\n")
    r = subprocess.run([YMNOTE], input=''.join(lines).encode(), stdout=subprocess.PIPE, check=True)
    pcm = np.frombuffer(r.stdout, '<i2').astype(np.float32) / 32768
    out, pos = [], 0
    for _ in patches:
        row = []
        for nt in notes:
            n = int((nt['gate'] + TAIL) * YSR)
            row.append(pcm[pos:pos + n])
            pos += n
        out.append(row)
    return out


def evaluate(patches, notes, tfeat):
    res = []
    rendered = render_fm(patches, notes)
    for p, row in zip(patches, rendered):
        cs3 = [cost(tf, features(y, YSR, nt)) for y, nt, tf in zip(row, notes, tfeat)]
        res.append((float(np.mean([c[0] for c in cs3])), float(np.mean([c[1] for c in cs3])),
                    float(np.mean([c[2] for c in cs3])), p))
    return res


def fit(prog, notes, tfeat, evals, seed):
    rng = np.random.default_rng(seed)
    n_rand = evals // 3
    pool = []
    for i in range(0, n_rand, 100):
        pool += evaluate([random_patch(rng) for _ in range(min(100, n_rand - i))], notes, tfeat)
    pool.sort(key=lambda r: r[0])
    best = pool[:6]
    done = n_rand
    while done < evals:
        kids = [mutate(best[int(rng.integers(0, len(best)))][3], rng) for _ in range(60)]
        best = sorted(best + evaluate(kids, notes, tfeat), key=lambda r: r[0])[:6]
        done += 60
    return best[0]


def wav(path, arrays, sr, gap=0.25):
    sil = np.zeros(int(gap * sr))
    y = np.concatenate([np.concatenate([a / (np.abs(a).max() + 1e-9) * 0.7, sil]) for a in arrays])
    sd.write_wav(path, y, sr)


def main():
    a = sys.argv[1:]
    rom = open(a[0], 'rb').read()
    out = a[1]
    progs = [int(x) for x in a[2].split(',')] if len(a) > 2 and not a[2].startswith('--') else list(PITCHED)
    evals = int(a[a.index('--evals') + 1]) if '--evals' in a else 2100
    seed0 = int(a[a.index('--seed') + 1]) if '--seed' in a else 1993
    compare = {}
    if '--compare' in a:
        for kv in a[a.index('--compare') + 1].split(','):
            n, p = kv.split(':')
            compare.setdefault(int(p), []).append(n)
    os.makedirs(out, exist_ok=True)
    ram = sd.aram_from_rom(rom)
    sc = oc.scan(ram, rom)
    gme = '--gme' in a
    if '--low' in a:
        global BANDS
        BANDS = BANDS_LOW
    if '--set' in a:
        ram = sd.voice_set(ram, rom, int(a[a.index('--set') + 1]))
    if '--wide' in a:
        global WIDE
        WIDE = True
    if '--cons' in a:
        global CONS
        CONS = [int(x) for x in a[a.index('--cons') + 1].split(',')]
    sfx = int(a[a.index('--sfx') + 1]) if '--sfx' in a else None
    off_arg = float(a[a.index('--offset') + 1]) if '--offset' in a else None
    tag = '' if sfx is None else f'_fx{sfx}'
    ins = cs.instruments(ram, cs.locate(ram))
    log = open(os.path.join(out, 'fit.log'), 'a')
    for prog in progs:
        if sfx is not None:
            notes, off = sfx_targets(ram, ins, sc, prog, sfx, off_arg)
        else:
            notes, off = targets(ram, ins, sc, prog)
            if off_arg is not None:
                notes = [dict(nt, midi=nt['key'] + off_arg) for nt in notes]
                off = off_arg
        if gme:
            import gme_solo
            import spc_notes
            spc, starts, total = spc_notes.build_spc(ram, ins[prog], notes)
            sp = os.path.join(out, f'{prog}{tag}_target.spc')
            open(sp, 'wb').write(spc)
            snes = spc_notes.split(gme_solo.render(sp, total + 0.5), starts, notes, gme_solo.SR)
            tsr = gme_solo.SR
        else:
            snes = [sd.render(ram, ins[prog], nt['key'], nt['gate'], nt['rel'], max_s=nt['gate'] + TAIL,
                              tail_db=-200) for nt in notes]
            snes = [np.pad(y, (0, max(0, int((nt['gate'] + TAIL) * sd.FS) - len(y)))) for y, nt in zip(snes, notes)]
            tsr = sd.FS
        tfeat = [features(y, tsr, nt) for y, nt in zip(snes, notes)]
        c, tim, env, p = fit(prog, notes, tfeat, evals, seed=seed0 + prog)
        jp = os.path.join(out, f'{prog}{tag}.json')
        if os.path.exists(jp) and json.load(open(jp))['cost'] <= round(c, 2):
            old = json.load(open(jp))
            print(f"prog {prog}: seed {seed0} cost {c:.2f}, kept the earlier fit ({old['cost']})", flush=True)
            continue
        cmp_ = {}
        if prog in compare:
            from patches import P
            from patches_fit import P as PF
            for name in compare[prog]:
                hp = P[name] if name in P else PF[name]
                ops = [{k: o[k] for k in OPKEYS} for o in hp['ops']]
                r = evaluate([dict(con=hp['con'], fb=hp['fb'], ops=ops)], notes, tfeat)[0]
                cmp_[name] = [round(r[0], 2), round(r[1], 2), round(r[2], 2)]
        fm = render_fm([p], notes)[0]
        wav(os.path.join(out, f'{prog}{tag}_snes.wav'), snes, tsr)
        wav(os.path.join(out, f'{prog}{tag}_fm.wav'), fm, YSR)
        rec = dict(prog=prog, offset=off, notes=notes, cost=round(c, 2), timbre_db=round(tim, 2),
                   env_db=round(env, 2), patch=p, bytes=to_bytes(p).hex(), compare=cmp_,
                   target='libgme' if gme else 'S-DSP model')
        if sfx is not None:
            rec['sfx'] = sfx
        json.dump(rec, open(jp, 'w'), indent=1)
        line = (f"prog {prog}{tag} (seed {seed0}): keys {[n['key'] for n in notes]} (+{off:.1f}) gate {notes[0]['gate']:.2f} "
                f"rel {notes[0]['rel']}: cost {c:.2f} (timbre {tim:.2f} dB, env {env:.2f} dB) CON {p['con']} "
                f"FB {p['fb']} MUL {[o['mul'] for o in p['ops']]} TL {[o['tl'] for o in p['ops']]}"
                + (f' vs {cmp_}' if cmp_ else ''))
        print(line, flush=True)
        log.write(line + '\n')
        log.flush()


if __name__ == '__main__':
    main()
