#!/usr/bin/env bash
# Builds and runs the host test of game/sandbox/sound.c on FF2's logged stage 1 sound calls;
# writes the latch values frame by frame to out/m5/sfxlog/latch_frames.tsv.
set -euo pipefail
P=$(cd "$(dirname "$0")/../../.." && pwd)
mkdir -p "$P/out/m5/test"
gcc -std=c99 -O2 -Wall -o "$P/out/m5/test/sound_host" "$P/tools/m5/test/sound_host.c"
"$P/out/m5/test/sound_host" "$P/out/m5/sfxlog/sfx.tsv" "$P/out/m5/sfxlog/latch_frames.tsv"
# the shell side: coins, cursors, initials, Demo Sounds, the demo play's music
gcc -std=c99 -O2 -Wall -o "$P/out/m5/test/shell_sound_host" "$P/tools/m5/test/shell_sound_host.c"
"$P/out/m5/test/shell_sound_host"
