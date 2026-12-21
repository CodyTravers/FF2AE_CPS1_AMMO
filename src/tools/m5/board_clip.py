#!/usr/bin/env python3
"""An A/B clip of one song's drum balance on the CPS-1 board's mix (milestone 5): FF2 (libgme,
the song from its start), ours on the board's mix now, ours with the drum voices re-levelled for
the board's mix. Ours is the driver model's per-voice renders that tools/m5/board_mix.py songs
left in its work dir (FM and OKI parts of each SNES voice, MAME's mix), the OKI parts through
the board's gain (board_mix.board_filter); a re-levelled drum voice is its OKI part scaled by
its step change (OKI attenuation steps of 3 dB, iterated as level_fit.py does on the board's
shares: relevel()), as an attenuation change in its arrangement would play it. Each segment is
matched in A-weighted level to FF2's over the clip. Picture: the label on black, 4:3.

--after <work dir>: a re-levelled build's board_mix.py work dir; its renders are the third
segment (FF2 | before | after).

usage: board_clip.py <board.json> <board_mix work dir> <out.mp4> <block> [seconds] [--after <work dir>]
"""
import json
import os
import subprocess
import sys
import tempfile
import wave

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import analyze as an  # noqa: E402
import board_gain as bg  # noqa: E402
import gme_solo  # noqa: E402
import moment_clip as mc  # noqa: E402

SR = 48000
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'


def resample(x, sr):
    t = np.arange(int(len(x) * SR / sr)) * sr / SR
    return np.interp(t, np.arange(len(x)), x)


def relevel(res, rounds=4):
    """OKI attenuation steps (3 dB) per drum voice, as tools/m5/level_fit.py iterates: each round
    every drum voice moves by round((its share - FF2's share) / 3) on the shares the steps so far
    give (the board's mix), never louder than now."""
    e0 = {v: 10 ** (p['board'] / 10) for v, p in res['voices'].items()}
    steps = {v: 0 for v, p in res['voices'].items() if p['kind'] == 'drum'}
    for _ in range(rounds):
        e = {v: e0[v] * 10 ** (-0.3 * steps.get(v, 0)) for v in e0}
        tot = sum(e.values())
        moved = False
        for v in steps:
            d = 10 * np.log10(e[v] / tot) - res['voices'][v]['ff2']
            k = max(0, steps[v] + int(round(d / 3.0)))
            moved |= k != steps[v]
            steps[v] = k
        if not moved:
            break
    return steps


def main():
    a = sys.argv[1:]
    after = a[a.index('--after') + 1] if '--after' in a else None
    a = [x for i, x in enumerate(a) if x != '--after' and not (i > 0 and a[i - 1] == '--after')]
    board = json.load(open(a[0]))
    work, out, n = a[1], a[2], int(a[3])
    res = json.load(open(os.path.join(work, 'board_mix.json')))[str(n)]
    secs = min(float(a[4]) if len(a) > 4 else 25.0, res['seconds'])
    off = res['from_s']
    x = gme_solo.render(os.path.join(work, f'start_s{n:02d}.spc'), off + secs)[int(off * gme_solo.SR):]
    ff2 = resample(x, gme_solo.SR)
    now = None
    rel = None
    steps = relevel(res)
    for v, p in res['voices'].items():
        for typ in ('fm', 'oki'):
            path = os.path.join(work, f's{n:02d}_v{v}_{typ}.wav')
            if not os.path.exists(path):
                continue
            y, sr = an.load(path)
            y = y[int(off * sr):int((off + secs) * sr)]
            if typ == 'oki':
                y = bg.board_filter(y, sr, board)
            y = resample(y, sr)
            k = steps.get(v, 0) if typ == 'oki' else 0
            now = y if now is None else now[:len(y)] + y[:len(now)]
            yr = y * 10 ** (-3.0 * k / 20)
            rel = yr if rel is None else rel[:len(yr)] + yr[:len(rel)]
    if after:                          # the re-levelled build's own renders in place of the scaled ones
        rel = None
        ra = json.load(open(os.path.join(after, 'board_mix.json')))[str(n)]
        for v in ra['voices']:
            for typ in ('fm', 'oki'):
                path = os.path.join(after, f's{n:02d}_v{v}_{typ}.wav')
                if not os.path.exists(path):
                    continue
                y, sr = an.load(path)
                y = y[int(off * sr):int((off + secs) * sr)]
                if typ == 'oki':
                    y = bg.board_filter(y, sr, board)
                y = resample(y, sr)
                rel = y if rel is None else rel[:len(y)] + y[:len(rel)]
    L = min(len(ff2), len(now), len(rel))
    if after:
        segs = [('FF2 (SNES)', ff2[:L]), ("Ours before, the board's mix (jtcps1)", now[:L]),
                ("Ours now: drums re-levelled for the board's mix", rel[:L])]
    else:
        segs = [('FF2 (SNES)', ff2[:L]), ("Ours now, the board's mix (jtcps1)", now[:L]),
                ('Ours, drums re-levelled for the board: ' + ', '.join(f'voice {v} -{3 * k} dB' for v, k in steps.items() if k)
                 if any(steps.values()) else 'Ours, no drum voice a step hot', rel[:L])]
    ref = mc.a_rms(ff2[:L])
    tmp = tempfile.mkdtemp(prefix='board_clip_')
    parts = []
    for i, (label, y) in enumerate(segs):
        y = y * 10 ** ((ref - mc.a_rms(y)) / 20)
        segs[i] = (label, y)
    pk = max(np.abs(y).max() for _, y in segs)
    for i, (label, y) in enumerate(segs):
        wv = os.path.join(tmp, f's{i}.wav')
        z = np.clip(y * 0.89 / pk * 32767, -32768, 32767).astype('<i2')
        with wave.open(wv, 'wb') as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(SR)
            w.writeframes(z.tobytes())
        tf = os.path.join(tmp, f's{i}.txt')
        open(tf, 'w').write(f'Song {n}\n' + label.replace(': ', '\n'))
        mp = os.path.join(tmp, f's{i}.mp4')
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'lavfi', '-i', f'color=c=black:s=640x480:r=30:d={L / SR:.3f}',
                        '-i', wv, '-vf', f"drawtext=fontfile={FONT}:textfile={tf}:x=16:y=200:fontsize=20:line_spacing=8:fontcolor=white",
                        '-c:v', 'libx264', '-pix_fmt', 'yuv420p', '-c:a', 'aac', '-b:a', '160k', '-shortest', mp], check=True)
        parts.append(mp)
    lst = os.path.join(tmp, 'list.txt')
    open(lst, 'w').write(''.join(f"file '{p}'\n" for p in parts))
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'concat', '-safe', '0', '-i', lst, '-c', 'copy', out], check=True)
    wout = os.path.splitext(out)[0]
    for i, (label, y) in enumerate(segs):
        z = np.clip(y * 0.89 / pk * 32767, -32768, 32767).astype('<i2')
        with wave.open(f'{wout}_{"ff2 now relevel".split()[i]}.wav', 'wb') as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(SR)
            w.writeframes(z.tobytes())
    print(f'{out}: 3 segments of {L / SR:.1f} s; drum steps {steps}')


if __name__ == '__main__':
    main()
