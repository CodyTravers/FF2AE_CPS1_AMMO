#!/usr/bin/env python3
"""Gathers arranged songs into one song list for the milestone 5 driver: each song is
arranged (tools/m5/arrange.py's build) under its own name; entry n plays on latch command
n + 1. tools/m5/rompack.py packs and places them (tools/m5/build_m5.sh takes the folder).
An arrangement module with a make(song) function (tools/m5/arr_auto.py's style) is called
with the song; otherwise its module attributes are the arrangement.

usage: songtable.py <out dir> <name>:<song.json>:<arr.py> [...] [--kit kit.json]
       writes <out>/songs.json
"""
import importlib.util
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arrange  # noqa: E402


def main():
    a = sys.argv[1:]
    out = a[0]
    kit, kit_meta = {}, None
    if '--kit' in a:
        kp = a[a.index('--kit') + 1]
        kit = json.load(open(kp))
        mp = os.path.join(os.path.dirname(kp), 'kit_meta.json')
        kit_meta = json.load(open(mp)) if os.path.exists(mp) else None
        a = a[:a.index('--kit')] + a[a.index('--kit') + 2:]
    os.makedirs(out, exist_ok=True)
    songs = []
    for spec in a[1:]:
        name, song_p, arr_p = spec.split(':')
        song = json.load(open(song_p))
        sp = importlib.util.spec_from_file_location('arr_' + name, arr_p)
        arr = importlib.util.module_from_spec(sp)
        sp.loader.exec_module(arr)
        if hasattr(arr, 'make'):
            arr = arr.make(song)
        res = arrange.build(song, arr, kit, kit_meta)
        songs.append(dict(name=name, **arrange.song_record(res)))
        print(f"{len(songs)}: {name} loop {res['loop_t']} end {res['end_t']} "
              f"bytes {sum(len(d) for _, _, d in res['chans'])}")
    json.dump(songs, open(os.path.join(out, 'songs.json'), 'w'))


if __name__ == '__main__':
    main()
