#!/usr/bin/env bash
# Builds the milestone 5 sound test set: the driver (tools/m5/z80) and the songs of a song
# folder (<song dir>/songs.json from tools/m5/songtable.py, or song.json from
# tools/m5/arrange.py) packed by tools/m5/rompack.py into rcm_09.11a; the OKI kit (<kit dir>:
# rcm_18.11c, rcm_19.12c); the rest of the megaman set from the sandbox build.
# usage: build_m5.sh <song dir> <kit dir> <out roms dir | -> [extra sdcc flags]
#        (-: only <song dir>/z80build/rcm_09.11a, no MAME set)
set -euo pipefail
P=$(cd "$(dirname "$0")/../.." && pwd)
song=$(realpath "$1"); kit=$(realpath "$2"); out=$3; shift 3
Z=$P/tools/m5/z80
b=$song/z80build; mkdir -p "$b"
sdasz80 -g -o "$b/crt0.rel" "$Z/crt0.s"
sdcc -mz80 --opt-code-speed -DM5_AUTOPLAY "$@" -I"$Z" -c -o "$b/driver.rel" "$Z/driver.c"
sdcc -mz80 --no-std-crt0 --code-loc 0x0200 --data-loc 0xD000 -o "$b/sound.ihx" \
  "$b/crt0.rel" "$b/driver.rel"
src=$song/songs.json; [ -f "$src" ] || src=$song/song.json
fx=(); [ -f "$song/sfx.json" ] && fx=(--sfx "$song/sfx.json")
python3 -I "$P/tools/m5/rompack.py" "$b/sound.ihx" "$src" "$b/rcm_09.11a" "$song/bytemap.txt" "${fx[@]}"
if [ "$out" = - ]; then echo "built $b/rcm_09.11a"; exit 0; fi
mkdir -p "$out/megaman"
cp "$P/out/roms_sandbox/megaman/"* "$out/megaman/"
cp "$b/rcm_09.11a" "$out/megaman/rcm_09.11a"
cp "$kit/rcm_18.11c" "$kit/rcm_19.12c" "$out/megaman/"
echo "built $out/megaman"
