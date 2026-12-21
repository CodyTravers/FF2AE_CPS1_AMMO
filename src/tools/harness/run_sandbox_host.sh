#!/usr/bin/env bash
# Build the host sandbox (tools/harness/sandbox_host.c) and run it from a FF2 work-RAM dump.
# usage: run_sandbox_host.sh <wram dump> [frames]
set -euo pipefail
P=$(cd "$(dirname "$0")/../.." && pwd)
mkdir -p "$P/out/harness"
gcc -std=c99 -O1 -Wall -Wextra -o "$P/out/harness/sandbox_host" "$P/tools/harness/sandbox_host.c" \
  "$P/game/engine/frame.c" "$P/game/engine/stage.c" "$P/game/engine/scenery.c" "$P/game/engine/scenery6.c" "$P/game/engine/ending.c" "$P/game/engine/fade.c" "$P/game/engine/container.c" "$P/game/engine/breakable.c" "$P/game/engine/car.c" "$P/game/engine/heading.c" "$P/game/engine/camprog.c" "$P/game/engine/item.c" "$P/game/engine/props.c" "$P/game/engine/venice.c" "$P/game/engine/level.c" "$P/game/engine/area.c" "$P/game/engine/combat.c" \
  "$P/game/engine/combat_glue.c" "$P/game/player/player.c" "$P/game/ai/thug.c" "$P/game/ai/grappler.c" "$P/game/ai/stalker.c" "$P/game/ai/charger.c" "$P/game/ai/leaper.c" "$P/game/ai/wrestler.c" "$P/game/ai/stomper.c" "$P/game/ai/thrower.c" "$P/game/ai/bruiser.c" "$P/game/ai/acrobat.c" "$P/game/ai/shrineboss.c" "$P/game/engine/anim.c" \
  "$P/game/engine/physics.c" "$P/game/engine/glue.c" "$P/game/engine/react.c" "$P/game/engine/boxes.c" \
  "$P/game/engine/slots.c" \
  "$P/game/engine/train.c" "$P/game/engine/bonus2.c" "$P/game/ai/roofboss.c"
"$P/out/harness/sandbox_host" "$P/rom/ff2.sfc" "$1" "${2:-300}"
