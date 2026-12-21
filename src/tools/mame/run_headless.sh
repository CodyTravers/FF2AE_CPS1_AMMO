#!/usr/bin/env bash
# usage: run_headless.sh <machine> <dir holding the machine's ROM folder> <scratch dir> [frames]
# Runs MAME headless with private cfg/nvram/state/snapshot folders and saves
# snapshots at the listed frames (default 300) into <scratch dir>/snap/<machine>/.
# MAME_TIMEOUT: seconds before MAME is killed (default 120).
set -euo pipefail
machine=$1; roms=$2; scratch=$3; frames=${4:-300}
mkdir -p "$scratch"/{cfg,nvram,sta,diff,snap}
here=$(cd "$(dirname "$0")" && pwd)
SNAP_FRAMES=$frames SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy \
timeout -s KILL ${MAME_TIMEOUT:-120} mame "$machine" -rompath "$roms" \
  -cfg_directory "$scratch/cfg" -nvram_directory "$scratch/nvram" \
  -state_directory "$scratch/sta" -diff_directory "$scratch/diff" \
  -snapshot_directory "$scratch/snap" \
  -video none -sound none -nothrottle -skip_gameinfo \
  -keyboardprovider none -mouseprovider none -joystickprovider none \
  -lightgunprovider none -uimodekey none \
  -autoboot_script "${MAME_SCRIPT:-$here/snap.lua}" ${MAME_EXTRA:-}
