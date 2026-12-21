#!/usr/bin/env bash
# Build the frame-by-frame check and run it on a recording.
# usage: run_frame_check.sh <capture dir> <entry> [mismatches to print]
#   entries: 818af0 thug frame, 81896d thug was hit, 82a2b2 player frame, 829bd7 player was hit
set -euo pipefail
P=$(cd "$(dirname "$0")/../.." && pwd)
mkdir -p "$P/out/harness"
FC=${FC_OUT:-$P/out/harness/frame_check}
gcc -std=c99 -O1 -Wall -Wextra -o "$FC" \
  "$P/tools/harness/frame_check.c" "$P/tools/harness/objects.c" "$P/game/player/player.c" \
  "$P/game/ai/thug.c" "$P/game/ai/grappler.c" "$P/game/ai/stalker.c" "$P/game/ai/charger.c" "$P/game/ai/leaper.c" "$P/game/ai/wrestler.c" "$P/game/ai/stomper.c" "$P/game/ai/thrower.c" "$P/game/ai/bruiser.c" "$P/game/ai/acrobat.c" "$P/game/ai/shrineboss.c" "$P/game/engine/anim.c" "$P/game/engine/physics.c" \
  "$P/game/engine/glue.c" "$P/game/engine/react.c" "$P/game/engine/boxes.c" "$P/game/engine/slots.c" "$P/game/engine/level.c" "$P/game/engine/stage.c" "$P/game/engine/scenery.c" "$P/game/engine/scenery6.c" "$P/game/engine/ending.c" "$P/game/engine/fade.c" "$P/game/engine/container.c" "$P/game/engine/breakable.c" "$P/game/engine/car.c" "$P/game/engine/heading.c" "$P/game/engine/camprog.c" "$P/game/engine/item.c" "$P/game/engine/props.c" "$P/game/engine/venice.c" "$P/game/engine/area.c" \
  "$P/game/engine/train.c" "$P/game/engine/bonus2.c" "$P/game/ai/roofboss.c"
"$FC" "$P/rom/ff2.sfc" "$1" "$2" "${3:-10}"
