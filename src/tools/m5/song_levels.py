#!/usr/bin/env python3
"""Part levels of an arrangement against FF2 (milestone 5): each SNES voice's share of the
mix, A-weighted, on the SNES (libgme, only that DSP voice sounding: tools/m5/gme_solo.py, the
DSP voice is 7 - the sequence voice) and in ours (the driver model with only that voice's
channels: tools/m5/drvmodel.py M5_SOLO, rendered by out/m5/bin/ymrender; an echo copy counts
with its source voice). Prints per voice both shares (dB under the whole mix) and the
attenuation change that would match ours to the SNES (FM steps 0.75 dB, OKI steps 3 dB).

Ours is measured over [from, from + seconds] of the song. 'loop' as seconds takes exactly one
loop of the song from its loop point (the driver's tick clock, tick_s): any stretch of one
loop's length inside the loop holds every part once, so the state's position in the loop does
not matter, and a song's intro is left out. A one-shot song: give the state's position in the
song as from (song_clip.py prints it).

--start: the .spc starts the song from its beginning (tools/m5/song_spc.py), so the SNES side is
measured over the same stretch as ours (from, from + seconds) instead of from the state's own
position.

Ours is on the CPS-1 board's mix (tools/m5/board_gain.py: jtcps1's balance, the OKI louder
against the FM than in MAME's mix); --mame: MAME's mix, as the earlier fits were made.

usage: song_levels.py <state.spc> <song.json> <arr.py> <kit dir> <work dir> [seconds|loop] [from s] [--start]
                      [--mame]
"""
import importlib.util
import json
import os
import subprocess
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import analyze as an  # noqa: E402
import arrange as ar  # noqa: E402
import board_gain as bg  # noqa: E402
import gme_solo  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
YMRENDER = os.path.join(HERE, '..', '..', 'out', 'm5', 'bin', 'ymrender')
UPDATE_S = 64 * (1024 - 131) / 3579545.0


def tick_s(song, t):
    """Seconds from the song's start to tick t on the driver's clock (tempo/256 ticks a
    driver update)."""
    loop_t, end_t = ar.song_span(song)
    ev = ar.tempo_events(song, loop_t, end_t) or [(0, 0x200)]
    s, prev_t, tempo = 0.0, 0, ev[0][1]
    for et, v in ev:
        if et >= t:
            break
        s += (et - prev_t) * UPDATE_S * 256 / tempo
        prev_t, tempo = et, v
    return s + (t - prev_t) * UPDATE_S * 256 / tempo


def a_energy(x, sr):
    X = np.fft.rfft(x)
    f = np.fft.rfftfreq(len(x), 1 / sr)
    y = np.fft.irfft(X * an.a_weight(np.maximum(f, 1.0)), len(x))
    return float(np.mean(y ** 2))


def main():
    a = sys.argv[1:]
    start = '--start' in a
    on_board = '--mame' not in a
    a = [x for x in a if x not in ('--start', '--mame')]
    spc, song_p, arr_p, kit, work = a[:5]
    os.makedirs(work, exist_ok=True)
    song = json.load(open(song_p))
    off = float(a[6]) if len(a) > 6 else 0.0
    if len(a) > 5 and a[5] == 'loop':
        loop_t, end_t = ar.song_span(song)
        off = tick_s(song, loop_t)
        secs = tick_s(song, end_t) - off
        print(f'one loop: ticks {loop_t}-{end_t}, ours from {off:.2f} s for {secs:.2f} s')
    else:
        secs = float(a[5]) if len(a) > 5 else 90.0
    sp = importlib.util.spec_from_file_location('arr', arr_p)
    arr = importlib.util.module_from_spec(sp)
    sp.loader.exec_module(arr)
    if hasattr(arr, 'make'):
        arr = arr.make(song)
    kitj = json.load(open(os.path.join(kit, 'kit.json')))
    meta = json.load(open(os.path.join(kit, 'kit_meta.json')))
    res = ar.build(song, arr, kitj, meta)
    sj = os.path.join(work, 'song.json')
    json.dump(ar.song_record(res), open(sj, 'w'))
    oki = os.path.join(work, 'oki.bin')
    with open(oki, 'wb') as f:
        for n in ('rcm_18.11c', 'rcm_19.12c'):
            f.write(open(os.path.join(kit, n), 'rb').read())
    voices = sorted({v for c in arr.CHANNELS for v in (c['src'] if isinstance(c['src'], list) else [c['src']])})
    chans_of = {v: [i for i, c in enumerate(arr.CHANNELS)
                    if v in (c['src'] if isinstance(c['src'], list) else [c['src']])] for v in voices}
    snes, ours = {}, {}
    for v in voices:
        if start:
            x = gme_solo.render(spc, off + secs, [7 - v])[int(off * gme_solo.SR):]
        else:
            x = gme_solo.render(spc, secs, [7 - v])
        snes[v] = a_energy(x, gme_solo.SR)
        y, sr = bg.model_render(sj, oki, chans_of[v], lambda i: arr.CHANNELS[i]['type'] == 'oki',
                                secs + off, work, f'solo{v}', on_board)
        y = y[int(off * sr):]
        ours[v] = a_energy(y, sr)
    ts, to = sum(snes.values()), sum(ours.values())
    print(f'{"voice":>5} {"channels":>12} {"SNES dB":>8} {"ours dB":>8} {"diff":>6}  change')
    for v in voices:
        ds = 10 * np.log10(snes[v] / ts + 1e-12)
        do = 10 * np.log10(ours[v] / to + 1e-12)
        d = do - ds
        kinds = {arr.CHANNELS[i]['type'] for i in chans_of[v]}
        step = 0.75 if kinds == {'fm'} else 3.0
        print(f'{v:5d} {",".join(map(str, chans_of[v])):>12} {ds:8.1f} {do:8.1f} {d:6.1f}  '
              f'{"+" if d > 0 else ""}{int(round(d / step))} att ({"/".join(sorted(kinds))})')


if __name__ == '__main__':
    main()
