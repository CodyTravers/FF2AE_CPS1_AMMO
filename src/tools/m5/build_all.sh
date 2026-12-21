#!/usr/bin/env bash
# Builds the milestone 5 sound set with every FF2 song (blocks 0-18) and the effect table:
# each song on its own arrangement (stage 1: arr_stage1_a4.py; song N: arr_sNN.py when it
# exists, else arr_auto.py's first pass), the effects (sfxtable.py), the driver and ROM
# (build_m5.sh). Song command N + 1 plays block N.
# usage: build_all.sh <song dir> <out roms dir | -> [kit dir] [extra sdcc flags]
# ROMSONGS: the decoded songs (tools/m5/romsongs.py), default out/m5/romsongs
set -euo pipefail
P=$(cd "$(dirname "$0")/../.." && pwd)
M=$P/tools/m5
out=$1; roms=$2; kit=${3:-$P/out/m5/kit_a4}; shift 2; [ $# -gt 0 ] && shift
specs=()
for n in $(seq 0 18); do
  s=$(printf 's%02d' "$n")
  arr=$M/arr_auto.py
  [ -f "$M/arr_$s.py" ] && arr=$M/arr_$s.py
  [ "$n" = 1 ] && arr=$M/arr_stage1_a4.py
  specs+=("$s:${ROMSONGS:-$P/out/m5/romsongs}/$s.json:$arr")
done
mkdir -p "$out"
(ulimit -v 4194304; python3 -I "$M/songtable.py" "$out" "${specs[@]}" --kit "$kit/kit.json")
(ulimit -v 4194304; python3 -I "$M/sfxtable.py" "$P/rom/ff2.sfc" "$kit" "$out/sfx.json")
# no autoplay: songs are started by latch commands
"$M/build_m5.sh" "$out" "$kit" "$roms" -UM5_AUTOPLAY "$@"
