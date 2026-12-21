#!/usr/bin/env bash
# The game's sound ROMs (milestone 5), built from the user's FF2 ROM (rom/ff2.sfc) at build
# time and never committed: the OKI kit (tools/m5/oki_conv.py kit: FF2's drums, crashes and
# effects, rendered from the ROM's samples), the songs decoded from the ROM
# (tools/m5/romsongs.py), every song and the effect table with the Z80 driver
# (tools/m5/build_all.sh, no autoplay). Writes <out>/z80/rcm_09.11a and <out>/oki/sf2_18.11c,
# sf2_19.12c (the names tools/build/pack_cps1.py takes). The kit is rebuilt only when missing or older than the ROM,
# oki_conv.py, snes_dsp.py or oki.py.
# usage: build_game_sound.sh <out dir>
set -euo pipefail
P=$(cd "$(dirname "$0")/../.." && pwd)
out=$(realpath -m "$1"); mkdir -p "$out"
rom=$P/rom/ff2.sfc
kit=$out/kit
if [ ! -f "$kit/kit.json" ] || [ "$rom" -nt "$kit/kit.json" ] || [ "$P/tools/m5/oki_conv.py" -nt "$kit/kit.json" ] \
   || [ "$P/tools/m5/snes_dsp.py" -nt "$kit/kit.json" ] || [ "$P/tools/m5/oki.py" -nt "$kit/kit.json" ]; then
  (ulimit -v 4194304; python3 -I "$P/tools/m5/oki_conv.py" kit "$rom" "$kit") > "$out/kit.log"
fi
if [ ! -f "$out/romsongs/s18.json" ] || [ "$rom" -nt "$out/romsongs/s18.json" ]; then
  (ulimit -v 4194304; python3 -I "$P/tools/m5/romsongs.py" "$rom" "$out/romsongs") > "$out/romsongs.log"
fi
ROMSONGS=$out/romsongs "$P/tools/m5/build_all.sh" "$out/songs" - "$kit" > "$out/songs.log"
mkdir -p "$out/z80" "$out/oki"
cp "$out/songs/z80build/rcm_09.11a" "$out/z80/rcm_09.11a"
cp "$kit/rcm_18.11c" "$out/oki/sf2_18.11c"
cp "$kit/rcm_19.12c" "$out/oki/sf2_19.12c"
echo "game sound: $out/z80/rcm_09.11a, $out/oki"
