#!/usr/bin/env python3
"""Instrument comparison clips with FF2's real SNES sound as the reference (milestone 5, step 4
redone): for each program, a phrase of FF2's song with only the DSP voice that plays it
sounding (libgme with the other voices muted, tools/m5/gme_solo.py: driver, envelopes, echo,
vibrato and portamento as on the SNES), then the same notes on arrangement A's hand patch and
on the fitted patch (ymfm, out/m5/bin/ymnote: one key-on per note, attenuation from the SNES
voice volume as the arranger maps it), level-matched by tools/m5/contact.py.

Programs that no captured song state plays (9, 30; 31 is in song 8, a one-shot that has ended
in every chain_2p_5kh state) use the test notes of tools/m5/spc_notes.py
(libgme, the fitted notes) instead of a phrase.

The phrase is found in the solo render by matching the S-DSP model's render of the decoded
notes (tools/m5/snes_dsp.py, dry) against it: 50 ms log-spectrum frames, the offset with the
highest correlation within the given search range.

usage: inst_ref.py <rom.sfc> <fmfit dir> <spc_notes dir> <work dir> <out prefix dir> [group...]
       groups: leads bass; writes <out>/m5_inst_<group>.{wav,mp4,srt}
"""
import json
import os
import subprocess
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arrange as ar  # noqa: E402
import capsnes_seq as cs  # noqa: E402
import fmfit  # noqa: E402
import gme_solo  # noqa: E402
import inst_groups as ig  # noqa: E402
import snes_dsp as sd  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, '..', '..')
SPEED = 1.0023        # FF2's songs run 0.23% faster than the nominal 16 ms step (round 2)
PRE = 0.15            # lead-in before the phrase's first note
TAIL = 0.6

# program -> (spc, DSP voice, song json, sequence voice, song-time window s, search range s)
# the DSP voice is 7 - the sequence voice (FF2's driver)
REFS = {
    19: ('out/m5/seg0.spc', 6, 'out/m5/stage1.json', 1, (10.8, 20.8), (0, 125)),
    15: ('out/m5/seg0.spc', 6, 'out/m5/stage1.json', 1, (72.85, 82.85), (-50, 80)),
    16: ('out/m5/seg0.spc', 6, 'out/m5/stage1.json', 1, (51.05, 61.05), (-50, 80)),
    28: ('out/m5/seg0.spc', 3, 'out/m5/stage1.json', 4, (10.8, 20.8), (0, 125)),
    29: ('out/m5/gsolo/s3_seg7.spc', 7, 'out/m5/romsongs/s03.json', 0, None, (-100, 100)),
}
GROUPS = {'leads': [19, 15, 16, 9], 'bass': [28, 29, 31, 30]}
RENDER_S = 200.0


class Song:
    def __init__(self, path):
        self.song = json.load(open(path))
        lt, et = ar.song_span(self.song)
        self.loop, self.end = lt, et
        self.horizon = et
        self.tempos = ar.tempo_events(self.song, lt, et)

    def secs(self, tick):
        s, pt, pv = 0.0, 0, self.tempos[0][1] if self.tempos else 0x200
        for t, v in self.tempos:
            if t >= tick:
                break
            s += (t - pt) * 256 / (62.5 * pv)
            pt, pv = t, v
        return (s + (tick - pt) * 256 / (62.5 * pv)) / SPEED

    def notes(self, voice, offset):
        ns = ar.notes_of(self.song['tracks'][voice], {}, horizon=self.horizon)
        out = []
        for i, n in enumerate(ns):
            t0 = self.secs(n['t'])
            nxt = self.secs(ns[i + 1]['t']) if i + 1 < len(ns) else self.secs(n['t'] + n['len'])
            out.append(dict(n, t0=t0, gate_s=self.secs(n['t'] + n['gate']) - t0, next_s=nxt,
                            midi=n['midi'] + offset))
        return out


def window_notes(notes, prog, win):
    if win is None:
        first = next(n for n in notes if n['prog'] == prog)
        win = (first['t0'] - 0.05, first['t0'] + 10.0)
    sel = [n for n in notes if win[0] <= n['t0'] < win[1]]
    if any(n['prog'] != prog for n in sel):
        raise ValueError(f'program {prog}: window {win} has other programs')
    return sel, win


def model_phrase(ram, ins, sel, t0):
    """Dry S-DSP model of the phrase (one voice: each note cut by the next key-on)."""
    n = int((sel[-1]['next_s'] - t0 + TAIL) * sd.FS)
    y = np.zeros(n)
    for k, nt in enumerate(sel):
        if nt['slur'] and k:
            continue
        a = int((nt['t0'] - t0) * sd.FS)
        j = k + 1
        while j < len(sel) and sel[j]['slur']:
            j += 1
        end = sel[j]['t0'] if j < len(sel) else nt['next_s'] + TAIL
        x = sd.render(ram, ins[nt['prog']], nt['key'], nt['gate_s'], None, max_s=end - nt['t0'] + 0.05,
                      tail_db=-200) * nt['vol']
        b = min(n, a + len(x), int((end - t0) * sd.FS))
        y[a:b] += x[:b - a]
    return y


def logspec(y, sr):
    h = int(sr * 0.05)
    m = len(y) // h
    fr = y[:m * h].reshape(m, h) * np.hanning(h)
    X = np.abs(np.fft.rfft(fr, axis=1))
    f = np.fft.rfftfreq(h, 1 / sr)
    edges = 55 * 2 ** (np.arange(0, 85) / 12)
    idx = np.searchsorted(edges, f)
    B = np.zeros((m, len(edges) + 1))
    for i in range(X.shape[1]):
        B[:, idx[i]] += X[:, i] ** 2
    B = np.log(B[:, 1:len(edges)] + 1e-9)
    return B - B.mean(axis=1, keepdims=True)


def align(solo, model, search, t0):
    """Render time of song time t0: the best match of the model phrase in the solo render."""
    S = logspec(solo, gme_solo.SR)
    M = logspec(model, sd.FS)
    act = np.linalg.norm(M, axis=1) > 0
    best = (-2.0, 0)
    lo = max(0, int((t0 + search[0]) / 0.05))
    hi = min(len(S) - len(M), int((t0 + search[1]) / 0.05))
    for k in range(lo, hi):
        W = S[k:k + len(M)]
        num = float(np.sum(W[act] * M[act]))
        den = float(np.linalg.norm(W[act]) * np.linalg.norm(M[act]) + 1e-9)
        if num / den > best[0]:
            best = (num / den, k)
    return best[1] * 0.05, best[0]


def fm_phrase(patch, sel, t0, transpose=0):
    """The phrase on one YM2151 patch: a key-on per note (slurred notes continue the previous
    key-on's sound at the new pitch only as a new key-on here), summed at the note times."""
    hexp = fmfit.to_bytes(patch).hex()
    lines, spans = [], []
    for nt in sel:
        ln = max(0.05, nt['next_s'] - nt['t0'])
        if nt is sel[-1]:
            ln += TAIL
        ln = round(ln, 3)
        lines.append(f"{hexp} {nt['midi'] + transpose:.3f} {min(nt['gate_s'], ln):.3f} {ln:.3f} "
                     f"{ar.vol_att(nt['vol'])}\n")
        spans.append((nt['t0'] - t0, ln))
    r = subprocess.run([fmfit.YMNOTE], input=''.join(lines).encode(), stdout=subprocess.PIPE, check=True)
    pcm = np.frombuffer(r.stdout, '<i2').astype(np.float32) / 32768
    total = int((sel[-1]['next_s'] - t0 + TAIL) * fmfit.YSR) + 1
    y = np.zeros(total, np.float32)
    pos = 0
    for st, ln in spans:
        n = int(ln * fmfit.YSR)
        a = int(st * fmfit.YSR)
        seg = pcm[pos:pos + n]
        b = min(total, a + len(seg))
        y[a:b] += seg[:b - a]
        pos += n
    return y


def hand_patch(name):
    from patches import P
    hp = P[name]
    return dict(con=hp['con'], fb=hp['fb'], ops=[{k: o[k] for k in fmfit.OPKEYS} for o in hp['ops']])


def main():
    a = sys.argv[1:]
    rom = open(a[0], 'rb').read()
    fit, gnotes, work, out = a[1], a[2], a[3], a[4]
    groups = a[5:] or list(GROUPS)
    os.makedirs(work, exist_ok=True)
    os.makedirs(out, exist_ok=True)
    ram = sd.aram_from_rom(rom)
    ins = cs.instruments(ram, cs.locate(ram))
    renders = {}
    log = open(os.path.join(work, 'inst_ref.log'), 'a')
    for g in groups:
        pairs = []
        for p in GROUPS[g]:
            rec = json.load(open(os.path.join(fit, f'{p}.json')))
            name = ig.NAMES.get(p, '')
            if p not in REFS:
                vers = [['FF2 (SNES, libgme; test notes)', os.path.join(gnotes, f'{p}_gme.wav')]]
                if p in ig.A_PATCH:
                    aw = os.path.join(work, f'{p}_A_notes.wav')
                    ig.render_a(rec, *ig.A_PATCH[p], aw)
                    vers.append([f'A ({ig.A_PATCH[p][0]})', aw])
                vers.append(['fitted (CPS-1)', os.path.join(fit, f'{p}_fm.wav')])
                keys = ', '.join(str(n['key']) for n in rec['notes'])
                pairs.append(dict(label=f'program {p} {name}, keys {keys}', versions=vers))
                continue
            spc, dv, sj, sv, win, search = REFS[p]
            song = Song(os.path.join(ROOT, sj))
            notes = song.notes(sv, rec['offset'])
            sel, win = window_notes(notes, p, win)
            t0 = sel[0]['t0'] - PRE
            key = (spc, dv)
            if key not in renders:
                renders[key] = gme_solo.render(os.path.join(ROOT, spc), RENDER_S, [dv])
            solo = renders[key]
            model = model_phrase(ram, ins, sel, t0)
            at, score = align(solo, model, search, t0)
            dur = sel[-1]['next_s'] - t0 + TAIL
            ref = solo[int(at * gme_solo.SR):int((at + dur) * gme_solo.SR)]
            rw = os.path.join(work, f'{p}_gme_phrase.wav')
            gme_solo.write_wav(rw, ref)
            sd.write_wav(os.path.join(work, f'{p}_model_phrase.wav'), model / (np.abs(model).max() + 1e-9) * 0.7)
            vers = [['FF2 (SNES, libgme)', rw]]
            if p in ig.A_PATCH:
                hn, tr = ig.A_PATCH[p]
                aw = os.path.join(work, f'{p}_A_phrase.wav')
                fmfit.wav(aw, [fm_phrase(hand_patch(hn), sel, t0, tr)], fmfit.YSR, gap=0)
                vers.append([f'A ({hn}{", octave up" if tr else ""})', aw])
            fw = os.path.join(work, f'{p}_fit_phrase.wav')
            fmfit.wav(fw, [fm_phrase(rec['patch'], sel, t0)], fmfit.YSR, gap=0)
            vers.append(['fitted (CPS-1)', fw])
            line = (f'program {p}: {os.path.basename(spc)} DSP voice {dv} (sequence voice {sv}), song '
                    f'{win[0]:.2f}-{win[1]:.2f} s, {len(sel)} notes, keys {min(n["key"] for n in sel)}-'
                    f'{max(n["key"] for n in sel)}; found at render {at:.2f} s (correlation {score:.2f})')
            print(line, flush=True)
            log.write(line + '\n')
            pairs.append(dict(label=f'program {p} {name}', versions=vers))
        pj = os.path.join(work, f'{g}_pairs.json')
        json.dump(pairs, open(pj, 'w'), indent=1)
        subprocess.run([sys.executable, '-I', os.path.join(HERE, 'contact.py'), pj,
                        os.path.join(out, f'm5_inst_{g}')], check=True)


if __name__ == '__main__':
    main()
