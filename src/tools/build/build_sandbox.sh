#!/usr/bin/env bash
# Build the sandbox ROM set (the coin-op shell and FF2 stage 1) into out/roms_sandbox/<set>.
# SANDBOX_SET: the MAME set and board (tools/build/pack_cps1.py: megaman, the default, or ffightae while the
# graphics fit its 2 MB).
# SANDBOX_BUILD / SANDBOX_ROMS / SANDBOX_ASSETS override the object, ROM set and asset folders.
# Sound (milestone 5, on by default): -DM5_SOUND and the M5 Z80 driver, songs and OKI kit built from
# rom/ff2.sfc by tools/m5/build_game_sound.sh into $M5_GAME (default out/m5/game); M5_SOUND=0 builds
# the stand-in Z80 program and OKI data (game/hw/out) without -DM5_SOUND.
# Assets first: tools/convert/build_sandbox_assets.py ... out/sandbox_assets (README).
set -euo pipefail
P=$(cd "$(dirname "$0")/../.." && pwd)
A=${SANDBOX_ASSETS:-$P/out/sandbox_assets}
SET=${SANDBOX_SET:-megaman}
O=${SANDBOX_BUILD:-$P/out/sandbox_build}
mkdir -p "$O"
# -mstrict-align -fno-store-merging: GCC 13 otherwise merges neighbouring byte
# stores into one word store at an odd offset (address error on a 68000);
# -fno-expensive-optimizations: likewise for loads (its bswap pass turns
# a | b << 8 from two bytes into a word load and a rotate, at odd offsets too).
# -O3: about 8% less CPU than -O2 in the standard runs (-Os: 14% more)
# -fno-tree-slp-vectorize -fno-tree-loop-vectorize: the 68000 has no vector registers, so GCC's vectorized
# loops are generic long-word code with prologues and epilogues (without them: ROM -4.6 KB, fewer frames over
# budget; README "Stream B")
SND_Z80=$P/game/hw/out/sf2_9.12a; SND_OKI=$P/game/hw/out; SND_DEF=""
if [ "${M5_SOUND:-1}" != 0 ]; then
  M5_GAME=${M5_GAME:-$P/out/m5/game}
  "$P/tools/m5/build_game_sound.sh" "$M5_GAME"
  SND_Z80=$M5_GAME/z80/rcm_09.11a; SND_OKI=$M5_GAME/oki; SND_DEF="-DM5_SOUND"
fi
# -flto: the whole program optimised at the link, so GCC inlines the engine's small functions across files (calls
# through the stack ABI cost more than most of their bodies; docs/speed/drum_bonus_study.md); lib68k.c is compiled
# without it (GCC's own calls to __mulsi3 / __udivsi3 ... are made after LTO's symbol resolution, which would drop
# them), and main.c keeps memset / memcpy (called by GCC itself), bo_ctx / c2_ctx / c3_ctx and bo_slot / bo_pal_slot /
# bo_find / bo_defer / bo_cull / hpc_fill (named only by asm) and the replay latches in_sys / in_p12 / in_p3 (found by
# name by tools/mame/sandbox.lua; LTO renames statics) visible. SANDBOX_LTO=0: the build without LTO (each file -O3 on
# its own, no cold units), for comparisons
LTO_FLAG=-flto; [ "${SANDBOX_LTO:-1}" = 0 ] && LTO_FLAG=""
CFLAGS="-m68000 -mstrict-align -fno-store-merging -fno-expensive-optimizations -O3 -fno-tree-slp-vectorize -fno-tree-loop-vectorize -ffreestanding -fno-builtin -nostdlib -fomit-frame-pointer $LTO_FLAG -Wall -I$A -DFF2_FLAT_DATA $SND_DEF ${EXTRA_CFLAGS:-}"
ASDEF=""; case " $EXTRA_CFLAGS " in *" -DFAULT_HALT "*) ASDEF="--defsym FAULT_HALT=1";; esac   # crt0: halt on a fault (else restart)
python3 -I "$P/tools/build/check_trace_pcs.py" "$P/game/sandbox/main.c" "$P/game/sandbox/later.c"   # sandbox_trace's pcs
m68k-linux-gnu-as -m68000 $ASDEF -o "$O/crt0.o" "$P/game/m0/crt0.s"
OBJS="$O/crt0.o"
BOT_SRC=""
case " ${EXTRA_CFLAGS:-} " in *" -DBOT "*) BOT_SRC=game/sandbox/bot.c ;; esac   # the play bot (a check, not FF2)
for src in game/sandbox/main.c game/sandbox/sound.c $BOT_SRC game/common/lib68k.c game/ai/thug.c game/ai/grappler.c game/ai/stalker.c game/ai/charger.c game/ai/leaper.c game/ai/wrestler.c game/ai/stomper.c game/ai/thrower.c game/ai/bruiser.c game/ai/acrobat.c game/ai/shrineboss.c game/player/player.c \
           game/engine/anim.c game/engine/physics.c game/engine/glue.c game/engine/react.c \
           game/engine/boxes.c game/engine/slots.c game/engine/frame.c game/engine/stage.c game/engine/scenery.c game/engine/scenery6.c game/engine/ending.c game/engine/fade.c game/engine/container.c game/engine/breakable.c game/engine/car.c game/engine/heading.c game/engine/camprog.c game/engine/item.c game/engine/props.c game/engine/venice.c game/engine/hud.c game/engine/level.c game/engine/area.c game/engine/combat.c \
           game/engine/combat_glue.c game/arcade/shell.c game/arcade/shell_engine.c game/arcade/select.c game/arcade/select_draw.c game/arcade/test_menu.c \
           game/engine/train.c game/engine/bonus2.c game/ai/roofboss.c \
           game/arcade/hud3_draw.c; do
  o="$O/$(echo "$src" | tr / _ | sed 's/\.c$/.o/')"
  # the cold units (the ending, the area loads, the shell, the select screen, the test menu, the 3-player HUD's draw,
  # the camera programs, the fades) at -Os: LTO's inlining grew them most for no frame that counts (LTO_COLD_FILES
  # overrides the list)
  cold=""; [ -n "$LTO_FLAG" ] && case " ${LTO_COLD_FILES-game/engine/ending.c game/engine/area.c game/arcade/shell.c game/arcade/shell_engine.c game/arcade/select.c game/arcade/select_draw.c game/arcade/test_menu.c game/arcade/hud3_draw.c game/engine/camprog.c game/engine/fade.c} " in *" $src "*) cold=-Os;; esac
  case $src in */lib68k.c) m68k-linux-gnu-gcc $CFLAGS -fno-lto -c -o "$o" "$P/$src" ;; *) m68k-linux-gnu-gcc $CFLAGS $cold -c -o "$o" "$P/$src" ;; esac
  OBJS="$OBJS $o"
done
m68k-linux-gnu-gcc $CFLAGS -c -o "$O/assets.o" "$A/assets.c"
m68k-linux-gnu-gcc $CFLAGS -c -o "$O/data.o" "$A/data.c"
m68k-linux-gnu-gcc $CFLAGS -c -o "$O/hud_assets.o" "$A/hud_assets.c"
m68k-linux-gnu-gcc $CFLAGS -c -o "$O/title_assets.o" "$A/title_assets.c"
m68k-linux-gnu-gcc $CFLAGS -c -o "$O/clear_assets.o" "$A/clear_assets.c"
EXTRA_OBJS=""
for a in player_pal hud3_assets select_assets title2_assets continue_assets demo_assets intro_assets scores_assets; do   # build_palettes3.py, build_hud3.py, build_select.py, build_title_screen.py, build_continue.py, build_demo.py, build_intro.py, build_scores.py
  m68k-linux-gnu-gcc $CFLAGS -c -o "$O/$a.o" "$A/$a.c"; EXTRA_OBJS="$EXTRA_OBJS $O/$a.o"
done
for a in later_assets cards_assets ending_assets endpic_assets endfig_assets scenefig_assets carhud_assets test_assets; do   # build_later_areas.py, build_stage_cards.py (stage 2 on), build_ending.py, build_ending_pics.py, build_ending_figs.py, build_scene_figs.py, build_car_hud.py, build_test_menu.py; main.c builds stage 1 alone without them
  if [ -f "$A/$a.c" ]; then m68k-linux-gnu-gcc $CFLAGS -c -o "$O/$a.o" "$A/$a.c"; EXTRA_OBJS="$EXTRA_OBJS $O/$a.o"; fi
done
m68k-linux-gnu-gcc $CFLAGS -T "$P/game/m0/link.ld" -Wl,-Map,"$O/sandbox.map" -Wl,--build-id=none \
  -o "$O/sandbox.elf" $OBJS "$O/assets.o" "$O/data.o" "$O/hud_assets.o" "$O/title_assets.o" "$O/clear_assets.o" $EXTRA_OBJS
m68k-linux-gnu-objcopy -O binary "$O/sandbox.elf" "$O/sandbox.bin"
# work RAM (link.ld: $FF0000-$FFDFFF; the stack and the check rings above): .data + .bss and what is left, at
# least RAM_MIN bytes (default 512) or the build fails
ram_free=$(m68k-linux-gnu-objdump -h "$O/sandbox.elf" | awk '$2 == ".data" || $2 == ".bss" { u += strtonum("0x" $3) } END { print 57344 - u }')
echo "work RAM free: $ram_free bytes"
if [ "$ram_free" -lt "${RAM_MIN:-512}" ]; then echo "error: work RAM free $ram_free bytes, under ${RAM_MIN:-512}" >&2; exit 1; fi
# a word or long access at an odd displacement is an address error on the 68000 (GCC has made
# them from a memset whose start its dead-store pass trimmed): listed as a warning
odd=$(m68k-linux-gnu-objdump -d "$O/sandbox.elf" | grep -E '\s(clr|mov|tst|add|sub|or|and|cmp|neg|not)[lw]\s' | grep -E '%[a-z0-9]+@\(-?[0-9]*[13579]\)' || true)
if [ -n "$odd" ]; then echo "warning: word / long accesses at odd displacements:" >&2; echo "$odd" >&2; fi
ls -l "$O/sandbox.bin"
python3 -I "$P/tools/build/pack_cps1.py" "$SET" "$O/sandbox.bin" "$A/gfx.bin" \
  "$SND_Z80" "$SND_OKI" "${SANDBOX_ROMS:-$P/out/roms_sandbox}/$SET"
