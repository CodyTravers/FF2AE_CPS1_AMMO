#!/usr/bin/env bash
# Run the whole asset chain (README: "Milestone 1 sandbox", "Milestone 2") into one folder, in the
# README's order: render_area_map (scratch maps), build_sandbox_assets, build_hud, build_title, build_clear, build_hud3,
# build_palettes3, build_select, build_title_screen, build_continue, build_demo, measure_stages (scratch map), build_intro, build_scores, and on megaman
# build_later_areas, build_later_fast and build_stage_cards (stage 2 and the car; they change nothing the others wrote), build_ending,
# build_ending_pics, build_ending_figs, build_scene_figs, build_car_hud, build_hud_bar0, build_hud_own2, build_hud_faces, build_test_menu
# and build_hud_extra; then build_cont_water.
# usage: [CPS1_BOARD=ffightae|megaman] [ASSET_INPUTS=<root>] [LATER_BOTS=run] [LOGIC_TREE=<dir>] build_assets.sh <out dir>
# CPS1_BOARD: the graphics layout (tools/convert/cps1_board.py; megaman when unset).
# ASSET_INPUTS: the folder holding rom/ff2.sfc (default: this tree). Every builder reads only the ROM and the
# committed tables (build_select and build_intro: rb23_select.tsv, rb23_intro.tsv; docs/rombuild_step23.md).
# The recorded run measurements (sprite scans, bot block-copy logs, the later areas' camera values and block
# copies) come from the committed tables in tools/rombuild/recorded (tools/convert/recorded.py,
# tools/rombuild/make_recorded.py), not from out/ or captures/ recordings.
# LATER_BOTS=run: run the later areas' PC bots (bot_host) into <out dir>/later_bot*.txt and use those logs
# instead of the committed ones (tools/rombuild/recorded/later_bots: the shipped build's 16 logs).
# LOGIC_TREE: the source tree whose PC bot plays stage 4 on (its logic; default: this tree; LATER_BOTS=run).
# The pictures some builders can draw (--preview) are left out: they do not change the assets.
# The stage backgrounds (render_area_map, build_sandbox_assets' stage part, measure_stages' maps, build_later_areas)
# come from the ROM and the recorded moments tools/rombuild/recorded/a_stage.tsv (tools/rombuild/grp_a_stage.py),
# their maps rendered into a scratch folder (removed at the end), not from out/stage1_maps or out/stage_budget.
set -euo pipefail
P=$(cd "$(dirname "$0")/../.." && pwd)
R=${ASSET_INPUTS:-$P}
O=$1
mkdir -p "$O"
cd "$R"
C="python3 -I $P/tools/convert"
T=$P/tools/rombuild/recorded                  # the recorded run measurements (tools/convert/recorded.py)
M=$(mktemp -d)                                # the stage maps rendered from the ROM (scratch)
trap 'rm -rf "$M"' EXIT
step() { echo "== $1 ($(date +%T))"; }
step render_area_map                          # stage 1's areas at a_stage.tsv's moments (work RAM, video frame)
for m in 0:s2p_502.wram_015060:f03400 1:s2p_508.wram_051060:f51064 2:s2p_516.wram_099120:f99120; do
  IFS=: read -r a w v <<< "$m"
  $C/render_area_map.py --rom rom/ff2.sfc $w $v "$M/stage1_maps/area$a" > /dev/null
done
step build_sandbox_assets
$C/build_sandbox_assets.py rom/ff2.sfc "$M/stage1_maps" \
  "$O" --moments --areas s2p_502.wram_015060 s2p_508.wram_051060 s2p_516.wram_099120 \
  --scan $T/scan_stage1.tsv $T/scan_knife_pickup.tsv --players 0,1,2 \
  --cgram 0:f03400 1:f51064 2:f99120 \
  --bgcopies $T/bgcopy_stage1.txt --video 0:f03400 \
  --wobble 2:8 --pset 0:0:0 --pset 0:528:1 --pset 0:1008:2 \
  --video 2:f99120 \
  --pset 2:0:4 --pset 2:672:6 --pcycle 2:s2p_516.wram_099120 > "$O/build.log"
step build_hud
$C/build_hud.py --rom rom/ff2.sfc --slots $T/b_hud_slots.tsv "$O" > "$O/hud.log"
step build_title
$C/build_title.py --rom rom/ff2.sfc "$O" > "$O/title.log"
step build_clear
$C/build_clear.py --rom rom/ff2.sfc "$O" > "$O/clear.log"
step build_hud3
$C/build_hud3.py --rom rom/ff2.sfc --slots $T/b_hud_slots.tsv "$O" > "$O/hud3.log"
step build_palettes3
$C/build_palettes3.py rom/ff2.sfc "$O" > "$O/pal3.log"
step build_select
$C/build_select.py "$O" --rom rom/ff2.sfc $T/rb23_select.tsv --screen sel/f000800 \
  --frame 1:sel/f000800:168 --frame 2:sel/f000800:88 > "$O/select.log"   # area 24's screen and frames: the table
step build_title_screen
$C/build_title_screen.py --rom rom/ff2.sfc $T/d_title.tsv "$O" > "$O/title2.out"
step build_continue
$C/build_continue.py rom/ff2.sfc --table $T/d_continue.tsv "$O" > "$O/continue.out"
step build_demo
$C/build_demo.py "$O"
step measure_stages                           # bonus 2's map (the intro's skyline), from the ROM
$C/measure_stages.py rom/ff2.sfc - "$M/stage_budget" --areas 11-11 --moments > /dev/null
step build_intro
$C/build_intro.py rom/ff2.sfc --table $T/rb23_intro.tsv "$O" --skyline "$M/stage_budget/maps/area11/bg1_map.png" \
  --floor spr:+4 > "$O/intro.out"            # the story's timeline: the table; 4 sprite codes held (rombuild_step23.md)
step build_scores
$C/build_scores.py --rom rom/ff2.sfc $T/d_title.tsv "$O" > "$O/scores.out"
# the later areas (milestone 3: stage 2 and the car), into the megaman extension ranges (README "Milestone 3"):
# a first pass, the PC bot through them (the block copies and frame keys its game shows), then the areas again
if [ "${CPS1_BOARD:-megaman}" = megaman ]; then
  LA="$C/build_later_areas.py rom/ff2.sfc - $O --moments --areas 3-22 --scan $T/scan_stage23.tsv $T/scan_stage4on.tsv --recorded $T/later_areas.tsv"
  step build_later_areas
  $LA > "$O/later.log"
  if [ "${LATER_BOTS:-}" = run ]; then
    for n in 2 3; do                           # from the boot: stage 1, stage 2, the car
      HOST_CFLAGS="$O/later_assets.c" SANDBOX_ASSETS="$O" MISSCHECK=1 BGCOPY=1 LOG=1000000 ARCADE=1 PLAYERS=$n \
        "$P/tools/bot/run_bot_host.sh" 53000 > "$O/later_bot$n.txt"
    done
    for n in 2 3; do                           # stage 3 from its start (the sandbox's -DSTART_AREA=7 game)
      HOST_CFLAGS="$O/later_assets.c" SANDBOX_ASSETS="$O" MISSCHECK=1 BGCOPY=1 LOG=1000000 ARCADE=1 PLAYERS=$n START=7 \
        "$P/tools/bot/run_bot_host.sh" 40000 > "$O/later_bot_s3_$n.txt"
    done
    for n in 2 3; do                           # stage 4 from its start, by the logic tree's bot
      (cd "${LOGIC_TREE:-$P}" && HOST_CFLAGS="$O/later_assets.c" SANDBOX_ASSETS="$O" MISSCHECK=1 BGCOPY=1 LOG=1000000 ARCADE=1 \
        PLAYERS=$n START=9 tools/bot/run_bot_host.sh 40000 > "$O/later_bot_s4_$n.txt")
    done
    for n in 2 3; do                           # stages 5 and 6 from their starts, and the whole game to the ending
      for s in 12 17; do
        HOST_CFLAGS="$O/later_assets.c" SANDBOX_ASSETS="$O" MISSCHECK=1 BGCOPY=1 LOG=1000000 ARCADE=1 PLAYERS=$n START=$s \
          "$P/tools/bot/run_bot_host.sh" 60000 > "$O/later_bot_s${s}_$n.txt"
      done
      HOST_CFLAGS="$O/later_assets.c" SANDBOX_ASSETS="$O" MISSCHECK=1 BGCOPY=1 LOG=1000000 ARCADE=1 PLAYERS=$n \
        "$P/tools/bot/run_bot_host.sh" 260000 > "$O/later_bot_all$n.txt"
    done
    L=$(ls "$O"/later_bot*.txt)
  else
    L=$(ls "$T"/later_bots/later_bot*.txt)        # the committed logs (the shipped build's)
  fi
  step build_later_areas_2
  $LA --copies $L --misses $L > "$O/later.log"
  step build_later_fast                       # the copies' cells as records and the street cells' occluders per state
  $C/build_later_fast.py "$O" rom/ff2.sfc > "$O/later_fast.log"   # (the ROM: the breaks' copies, spread by later.c)
  step build_stage_cards
  $C/build_stage_cards.py rom/ff2.sfc "$O" --rom --card 2 --card 3 --card 4 --card 5 --card 6 \
    --clear 2 --clear 3 --clear 4 --clear 5 --car --go --rescue > "$O/cards.log"
  step build_ending                           # the ending's text font (after the cards' scroll1 codes)
  $C/build_ending.py "$O" --rom rom/ff2.sfc > "$O/ending.log"
  step build_ending_pics                      # the ending's pictures (after the later areas' scroll2 / scroll3 codes)
  $C/build_ending_pics.py "$O" --rom rom/ff2.sfc $T/d_ending_pics.tsv > "$O/ending_pics.log"   # scenes, areas, columns: the table
  step build_ending_figs                      # the ending's sprite frames unwidened (after the pictures' sprite tile)
  $C/build_ending_figs.py rom/ff2.sfc "$O" > "$O/ending_figs.log"
  step build_scene_figs                       # the scenes between stages' figures as scroll3 pictures (after the ending's scroll3 codes)
  $C/build_scene_figs.py "$O" > "$O/scene_figs.log"
  step build_car_hud                          # the bonus stages' big digits at player 1's odd column (after the ending's scroll1 codes)
  $C/build_car_hud.py --rom rom/ff2.sfc "$O" > "$O/car_hud.log"
  step build_hud_bar0                         # player 1's bar start at the odd column 3, widened (after the bonus digits' scroll1 codes)
  $C/build_hud_bar0.py --rom rom/ff2.sfc "$O" > "$O/hud_bar0.log"
  step build_hud_own2                         # the 2-player HUD's own names and portraits widened (after the bar start's scroll1 codes)
  $C/build_hud_own2.py --rom rom/ff2.sfc "$O" > "$O/hud_own2.log"
  step build_hud_faces                        # the object panels' portraits as scroll1 cells, both layouts (after the own portraits' scroll1 codes)
  $C/build_hud_faces.py --rom rom/ff2.sfc "$O" > "$O/hud_faces.log"
  step build_test_menu                        # the test / service menu's font, bars, crosshatch, DIP switches (after the portraits' scroll1 codes)
  $C/build_test_menu.py --rom rom/ff2.sfc $T/d_title.tsv "$O" > "$O/test_menu.log"
  step build_hud_extra                        # the 2-player HUD's pairs and names hud_assets.h lacks (after every other builder's scroll1 codes)
  $C/build_hud_extra.py --rom rom/ff2.sfc "$O" > "$O/hud_extra.log"
fi
step build_cont_water                         # the continue screen's waterfalls, splash and water (after the scores' sprite and scroll2 codes)
$C/build_cont_water.py --rom rom/ff2.sfc $T/d_continue.tsv "$O" > "$O/cont_water.log"
step build_sprite_blocks                      # the most drawn sprite frames as CPS-1 block sprites (codes from ENDFIG_SPR_END up, 800; last: it rewrites assets.h's Frame)
$C/build_sprite_blocks.py "$O" $T/scan_stage1.tsv $T/scan_stage23.tsv $T/scan_stage4on.tsv --budget 800 > "$O/blocks.log"
step done
