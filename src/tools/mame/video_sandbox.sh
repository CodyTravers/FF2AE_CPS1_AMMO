#!/usr/bin/env bash
# Record the sandbox's scripted run as a video (headless MAME -aviwrite, then MP4 at 4:3).
# usage: [FRAMES=n] [SANDBOX_PLAY=long] video_sandbox.sh <scratch dir>
# SANDBOX_SET: the MAME set (megaman, the default, or ffightae; tools/build/build_sandbox.sh), its ROM folder in SANDBOX_ROMS.
# The raw AVI (snap/sandbox.avi, several GB) is removed once the MP4 is encoded (ffmpeg exit 0 and
# a non-empty sandbox.mp4); it is kept when the encoding fails, or with KEEP_AVI=1 (lossless frames
# for pixel counts).
set -euo pipefail
P=$(cd "$(dirname "$0")/../.." && pwd)
mkdir -p "$1"
MAME_EXTRA="-aviwrite sandbox.avi" SANDBOX_LOG="$1/sandbox_log.tsv" MAME_SCRIPT="$P/tools/mame/sandbox.lua" \
  "$P/tools/mame/run_headless.sh" "${SANDBOX_SET:-megaman}" "${SANDBOX_ROMS:-$P/out/roms_sandbox}" "$1" "${FRAMES:-900}"
avi=$(find "$1" -name sandbox.avi | head -1)
# a CPS-1 monitor shows the 384 x 224 picture at 4:3: 896 x 672 (square pixels would
# make everything 1.29 times too wide)
if ffmpeg -y -loglevel error -i "$avi" -vf "scale=896:672:flags=lanczos,setsar=1" -c:v libx264 -pix_fmt yuv420p -crf 18 "$1/sandbox.mp4" \
    && [ -s "$1/sandbox.mp4" ]; then
  if [ "${KEEP_AVI:-0}" != 1 ]; then rm -f -- "$avi"; echo "removed $avi (encoded)"; fi
else
  echo "encoding failed: kept $avi" >&2
  exit 1
fi
ls -l "$1/sandbox.mp4"
