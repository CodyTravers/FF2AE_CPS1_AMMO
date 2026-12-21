#!/usr/bin/env python3
"""Effect comparison clips (milestone 5): every effect of the driver's table as FF2 plays it
(libgme, the effect alone: tools/m5/sfx_spc.py) and ours on the real driver in MAME (latch
command $80 + n, no music), level-matched by tools/m5/contact.py, in groups.

  sfx_clips.py cmds <sfx.json> <schedule.json>    the latch commands (M5_CMDS for
                                                   tools/m5/drv_check.lua) and their frames
  sfx_clips.py clips <rom.sfc> <base.spc> <schedule.json> <mame.wav> <out dir>
                                                   pairs, checks and one mp4 per group

Checks per effect (printed, and FLAG when off): length (to 40 dB under the peak) ratio, the
spectral centroid ratio and the envelope correlation (10 ms RMS in dB) of ours against FF2's.
"""
import json
import os
import subprocess
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import analyze as an  # noqa: E402
import gme_solo  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
FPS = 59.637
UPDATE_S = 64 * (1024 - 131) / 3579545.0
START = 120

# what each effect is, from where the game plays it (the engine's eng_sound calls, FF2's
# routines) and its SNES sample (tools/m5/catalog.py); "?" where neither tells
NAMES = {
    1: ('hits', 'punch'), 2: ('hits', 'heavy punch'), 3: ('hits', 'swing'), 4: ('hits', 'body hits the floor'),
    5: ('ui', 'title card letter typed (area.c), also a boss hit'), 6: ('hits', 'thud'),
    7: ('misc', 'short noise'), 8: ('misc', 'noise burst'), 9: ('weapons', 'blade / metal'), 10: ('misc', 'noise'),
    11: ('breakables', 'breakable smashed (breakable.c, container.c)'),
    12: ('breakables', 'car part breaks, prop hit (FM; story scene A)'),
    13: ('ui', 'menu cursor, bonus tally tick (FM; $80:A8E9, $80:DD61, car.c)'),
    14: ('ui', 'menu confirm, character picked (FM; $80:A8F4, $80:DD6F)'),
    15: ('hits', 'punch 2'), 16: ('hits', 'boss attack'), 17: ('weapons', 'blade 2'), 18: ('misc', 'noise 2'),
    19: ('voices', 'player voice 1'), 20: ('voices', 'player voice 2'), 21: ('voices', 'voice 3'),
    22: ('voices', 'voice 4'), 27: ('voices', 'player voice 5'), 28: ('voices', 'voice 6'), 29: ('voices', 'voice 7'),
    30: ('weapons', 'weapon 3'), 31: ('weapons', 'weapon 4'), 32: ('weapons', 'weapon 5'),
    34: ('voices', 'enemy cry 1'), 35: ('voices', 'enemy cry 2'), 36: ('voices', 'enemy cry 3'),
    37: ('voices', 'enemy cry 4'), 38: ('voices', 'enemy cry 5'), 39: ('voices', 'enemy cry 6'),
    41: ('voices', 'enemy cry 7'), 42: ('voices', 'enemy cry 8'), 43: ('voices', 'enemy cry 9'),
    44: ('voices', 'enemy cry 10'), 45: ('weapons', 'weapon 6'), 46: ('voices', 'enemy cry 11'),
    47: ('weapons', 'weapon 7'), 48: ('misc', 'ending scene sound 1 ($80:BE28 table)'),
    49: ('misc', 'story scene C / ending sound ($80:AE25)'),
    50: ('misc', 'ending scene sound 3 ($80:BE28 table)'), 51: ('misc', 'ending scene sound 4 ($80:BE28 table)'),
    52: ('hits', 'punch 3'), 53: ('hits', 'slam (stomper.c)'), 54: ('breakables', 'crash'), 55: ('weapons', 'throw'),
    56: ('breakables', 'metal clatter: knife dropped, car wrecked (item.c, car.c)'), 57: ('hits', 'stomper hit, thrown item (kind $39: stomper.c, item.c)'),
    60: ('breakables', 'car / container hit (car.c, container.c)'),
    62: ('ui', 'continue count out, prop knocked (props.c)'), 63: ('ui', 'extra life (FM; player.c)'),
    64: ('ui', 'item picked up, the coin sound (FM; item.c)'), 65: ('ui', 'continue count (FM; $80:E39C)'),
    66: ('ui', 'pause (FM; $80:DDED)'), 67: ('misc', 'bonus stage 2 spark (bonus2.c)'),
    68: ('voices', 'area 10 voice ($80:D57C)'), 69: ('misc', 'cut-scene brake (camprog.c $82:922B)'),
    70: ('ui', 'title glint ($80:B860)'), 71: ('voices', 'story scene E / ending voice ($80:B03B)'),
    72: ('misc', 'thunder, ending beats ($80:AEBF)'), 73: ('misc', 'FM effect 73'),
}


def slot_s(e):
    if e['kind'] == 'oki':
        return e['len'] * UPDATE_S + 0.8
    return 6.0 if e['id'] == 73 else 4.0


def cmds(sfx_p, sched_p):
    sfx = [e for e in json.load(open(sfx_p)) if e.get('kind') in ('oki', 'fm')]
    f, out, c = START, [], []
    for e in sfx:
        out.append(dict(id=e['id'], kind=e['kind'], frame=f, slot=slot_s(e)))
        c += [f'{f}:{0x80 + e["id"]:02X}', f'{f + 1}:FF']
        f += int(slot_s(e) * FPS) + 2
    json.dump(dict(effects=out, frames=f + 60), open(sched_p, 'w'))
    print(','.join(c))
    print(f'# {len(out)} effects, {f + 60} frames', file=sys.stderr)


def trim(y, sr, floor_db=40.0):
    env = np.sqrt(np.convolve(y * y, np.ones(int(sr * 0.01)) / int(sr * 0.01), 'same'))
    pk = env.max() + 1e-12
    on = np.nonzero(env > pk * 10 ** (-floor_db / 20))[0]
    if not len(on):
        return y[:int(0.3 * sr)], 0.0
    a, b = on[0], on[-1]
    return y[max(0, a - int(0.005 * sr)):b + int(0.02 * sr)], (b - a) / sr


def centroid(y, sr, top=3700.0):
    """Spectral centroid below `top` (the OKI band: what ours cannot carry above it is not
    counted against it)."""
    X = np.abs(np.fft.rfft(y * np.hanning(len(y)))) ** 2
    f = np.fft.rfftfreq(len(y), 1 / sr)
    X = X * (f < top)
    return float(np.sum(f * X) / (np.sum(X) + 1e-12))


def env_db(y, sr, n):
    h = max(1, int(sr * 0.01))
    m = len(y) // h
    e = 20 * np.log10(np.sqrt(np.mean(y[:m * h].reshape(m, h) ** 2, axis=1)) + 1e-6)
    e = np.maximum(e - e.max(), -40)
    return np.pad(e, (0, max(0, n - len(e))), constant_values=-40)[:n]


def clips(rom, base, sched_p, wav_p, out):
    os.makedirs(out, exist_ok=True)
    sched = json.load(open(sched_p))['effects']
    y, sr = an.load(wav_p)
    groups = {}
    for e in sched:
        n = e['id']
        sp = os.path.join(out, f'e{n:02d}.spc')
        subprocess.run([sys.executable, '-I', os.path.join(HERE, 'sfx_spc.py'), rom, base, str(n), sp], check=True)
        x = gme_solo.render(sp, e['slot'])
        x, ls = trim(x, gme_solo.SR)
        t0 = e['frame'] / FPS
        o, lo = trim(y[int(t0 * sr):int((t0 + e['slot']) * sr)], sr)
        xs, os_ = os.path.join(out, f'e{n:02d}_snes.wav'), os.path.join(out, f'e{n:02d}_ours.wav')
        gme_solo.write_wav(xs, x)
        import wave
        with wave.open(os_, 'wb') as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(sr)
            w.writeframes(np.clip(o / (np.abs(o).max() + 1e-9) * 0.5 * 32767, -32768, 32767).astype('<i2').tobytes())
        cr = centroid(o, sr) / (centroid(x, gme_solo.SR) + 1e-9)
        k = 100
        corr = float(np.corrcoef(env_db(x, gme_solo.SR, k), env_db(o, sr, k))[0, 1])
        lr = lo / (ls + 1e-9)
        flag = 'FLAG' if (lr < 0.6 or lr > 1.6 or cr < 0.6 or cr > 1.7 or corr < 0.6) else ''
        g, name = NAMES.get(n, ('misc', '?'))
        print(f'{n:3d} {e["kind"]:3s} {g:10s} {name:28s} length FF2 {ls:5.2f} s ours {lo:5.2f} s ({lr:4.2f}); '
              f'centroid ratio {cr:4.2f}; envelope corr {corr:5.2f} {flag}', flush=True)
        groups.setdefault(g, []).append(dict(label=f'effect {n}: {name}', snes=xs, ours=os_, gap=0.3))
    for g, pairs in groups.items():
        pj = os.path.join(out, f'{g}_pairs.json')
        json.dump(pairs, open(pj, 'w'))
        subprocess.run([sys.executable, '-I', os.path.join(HERE, 'contact.py'), pj, os.path.join(out, f'm5_sfx_{g}')],
                       check=True)


def main():
    a = sys.argv[1:]
    if a[0] == 'cmds':
        cmds(a[1], a[2])
    else:
        clips(*a[1:6])


if __name__ == '__main__':
    main()
