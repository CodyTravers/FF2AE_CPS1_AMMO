#!/usr/bin/env bash
# Builds the real-board sound test (checks R1-R3: tools/m5/z80/boardtest.c) as sound ROMs for
# the megaman set: rcm_09.11a (Z80), rcm_18.11c and rcm_19.12c (OKI), into <out dir>, and a
# MAME set <out dir>/megaman (the sandbox's set with these three ROMs) to check it.
# usage: board_test.sh <out dir>
set -euo pipefail
P=$(cd "$(dirname "$0")/../.." && pwd)
Z=$P/tools/m5/z80
out=$(realpath -m "$1"); b=$out/build; mkdir -p "$b"
sdasz80 -g -o "$b/crt0.rel" "$Z/crt0.s"
sdcc -mz80 --opt-code-speed -c -o "$b/boardtest.rel" "$Z/boardtest.c"
sdcc -mz80 --no-std-crt0 --code-loc 0x0200 --data-loc 0xD000 -o "$b/boardtest.ihx" "$b/crt0.rel" "$b/boardtest.rel"
(ulimit -v 4194304; python3 -I "$P/tools/m5/board_test.py" "$b/boardtest.ihx" "$out")
mkdir -p "$out/megaman"
cp "$P/out/roms_sandbox/megaman/"* "$out/megaman/"
cp "$out/rcm_09.11a" "$out/rcm_18.11c" "$out/rcm_19.12c" "$out/megaman/"
echo "built $out (three sound ROMs) and $out/megaman"
