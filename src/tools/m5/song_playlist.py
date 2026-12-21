#!/usr/bin/env python3
"""A listening playlist of every song (milestone 5): ours only, the first SECONDS of each song
(the whole song when shorter) from a MAME render of all songs in turn (tools/m5/drv_check.lua
with the song commands of a schedule, as for the song clips), each labelled with its number and
where the game plays it, level-matched and joined by tools/m5/contact.py (one mp4, a phone
plays it).

usage: song_playlist.py <songs.wav> <schedule.json> <out prefix> [seconds]
"""
import json
import os
import subprocess
import sys
import wave

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import analyze as an  # noqa: E402

FPS = 59.637
# where each song block plays (FF2's call sites; a whole-game run's music starts, area by area)
WHERE = {
    0: 'the CAPCOM logo (attract)',
    1: 'stage 1, Hong Kong (and stage 6 near the end)',
    2: 'stage 2, France',
    3: 'stage 1 area 2, stage 3 Holland, stage 4 and 6 later areas',
    4: 'stage 5 and 6 later areas',
    5: 'stage 5, Italy',
    6: 'stage 6, Japan',
    7: 'not heard in a whole-game run (the option menu\'s sound test plays it)',
    8: 'the bonus stages (car, sparks)',
    9: 'the attract story (and an ending scene)',
    10: 'the ending',
    11: 'game start (stage 1 title card)',
    12: 'character select',
    13: 'stage clear',
    14: 'the rescue scene (the last stage)',
    15: 'continue',
    16: 'not heard in a whole-game run (the option menu\'s sound test plays it)',
    17: 'stage 4, England',
    18: 'the ending (a scene)',
}


def main():
    a = sys.argv[1:]
    wav, sched, out = a[0], a[1], a[2]
    secs = float(a[3]) if len(a) > 3 else 30.0
    y, sr = an.load(wav)
    songs = json.load(open(sched))['songs']
    work = out + '_parts'
    os.makedirs(work, exist_ok=True)
    items = []
    for s in songs:
        n = s['block']
        t0 = s['frame'] / FPS
        ln = min(secs, s['dur'] - 1.0)
        x = y[int(t0 * sr):int((t0 + ln) * sr)]
        fade = int(1.0 * sr)
        if len(x) > fade and ln >= secs:
            x = x.copy()
            x[-fade:] *= np.linspace(1, 0, fade)
        p = os.path.join(work, f'song{n:02d}.wav')
        with wave.open(p, 'wb') as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(sr)
            w.writeframes(np.clip(x / (np.abs(x).max() + 1e-9) * 0.7 * 32767, -32768, 32767).astype('<i2').tobytes())
        items.append(dict(label=f'Song {n}: {WHERE[n]}', versions=[['ours', p]], gap=1.0))
    pj = out + '_items.json'
    json.dump(items, open(pj, 'w'))
    subprocess.run([sys.executable, '-I', os.path.join(HERE, 'contact.py'), pj, out], check=True)


if __name__ == '__main__':
    main()
