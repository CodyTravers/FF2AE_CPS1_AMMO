#!/usr/bin/env bash
# Run the sandbox ROM set headless in MAME.
# usage: run_sandbox.sh <scratch dir> [snapshot frames]
# SANDBOX_SET: the MAME set (megaman, the default, or ffightae; tools/build/build_sandbox.sh), its ROM folder in SANDBOX_ROMS.
set -euo pipefail
P=$(cd "$(dirname "$0")/../.." && pwd)
mkdir -p "$1"
SANDBOX_LOG="$1/sandbox_log.tsv" MAME_SCRIPT="$P/tools/mame/sandbox.lua" \
  "$P/tools/mame/run_headless.sh" "${SANDBOX_SET:-megaman}" "${SANDBOX_ROMS:-$P/out/roms_sandbox}" "$1" "${2:-50,120,200,260,330,450,600,680,820,900}"
