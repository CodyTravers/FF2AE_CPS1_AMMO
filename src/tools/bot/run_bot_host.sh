#!/usr/bin/env bash
# Build tools/bot/bot_host.c (the sandbox's game with the play bot, on the PC) and run it.
# usage: [LOG=n] [FROM=a TO=b] [HASH=n] [EN=1] [HP=1] [EHP=1] [START=area] [PLAYERS=3] [ARCADE=1 [DSW=a,b,c] [BOTMASK=n] [FF2_RULES=1]] run_bot_host.sh [frames]
# SANDBOX_ASSETS: the asset folder (default out/sandbox_assets)
# BOT_HOST_DIR: where the program is built (default out/bot; one per concurrent user)
# (the bot's tuning: REACH, PRESS, BHIT, BOFF, BJUMP, BSPEC, BFOOD; see tools/bot/bot_host.c)
# DATA_FLAGS= (empty): data reads from rom/ff2.sfc, reads outside the banks the
# CPS-1 build carries listed. Needs the sandbox assets (out/sandbox_assets, README "Milestone 1 sandbox").
set -euo pipefail
P=$(cd "$(dirname "$0")/../.." && pwd)
A=${SANDBOX_ASSETS:-$P/out/sandbox_assets}
B=${BOT_HOST_DIR:-$P/out/bot}
mkdir -p "$B"
SRC="tools/bot/bot_host.c game/sandbox/bot.c game/ai/thug.c game/ai/grappler.c game/ai/stalker.c game/ai/charger.c game/ai/leaper.c game/ai/wrestler.c game/ai/stomper.c game/ai/thrower.c game/ai/bruiser.c game/ai/acrobat.c game/ai/shrineboss.c game/player/player.c
     game/engine/anim.c game/engine/physics.c game/engine/glue.c game/engine/react.c game/engine/boxes.c game/engine/slots.c game/engine/frame.c game/engine/stage.c
     game/engine/scenery.c game/engine/scenery6.c game/engine/ending.c game/engine/fade.c game/engine/container.c game/engine/breakable.c game/engine/car.c game/engine/heading.c game/engine/camprog.c game/engine/item.c game/engine/props.c game/engine/venice.c
     game/engine/level.c game/engine/area.c game/engine/combat.c game/engine/combat_glue.c
     game/engine/train.c game/engine/bonus2.c game/ai/roofboss.c
     game/arcade/shell.c game/arcade/select.c game/arcade/shell_engine.c"
( cd "$P" && gcc -std=c99 -O2 -Wall ${DATA_FLAGS--DFF2_FLAT_DATA} -I"$A" -o "$B/bot_host" $SRC "$A/assets.c" "$A/data.c" ${HOST_CFLAGS:-} )
"$B/bot_host" "${1:-3600}"
