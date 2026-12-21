#!/usr/bin/env bash
# Run every frame-by-frame check on every recording in captures/rec2, and on the
# later-stage recordings listed in M3 (captures/m3/<kind>/<session>, entry), and print
# one line each: recording, session, compared, matching, not ported.
# JOBS=n runs n checks at once (default 1); the table is the same.
P=$(cd "$(dirname "$0")/../.." && pwd)
declare -A ENTRY=(
  [player_frame]=82a2b2 [player_hit]=829bd7 [thug_frame]=818af0 [thug_hit]=81896d
  [level_script]=82967d [camera]=80a025 [stage_time]=82c923 [ramp]=80d5b2
  [go_reminder]=829a85 [shake]=8091a1 [wall_probe]=8185bd [scenery27]=81f113
  [scenery28]=81f19c [scenery29]=81f221 [container]=82d239 [container_hit]=82d4be
  [item]=82d696 [item_picked]=82d714 [t05_frame]=819567 [t05_hit]=819bb1 [t08_frame]=81adfd [deep_hit]=81896d [t04_frame]=819033 [t07_frame]=81a82c [t06_frame]=819d61
  [camprog]=80d938 [player_deep]=82a2b2 [objects]=81824b [objects60]=81824b
  [area_teardown]=80db56 [area_load]=80db6d [area_setup]=80da77 [area_level]=8295ef
  [area_clear0]=82c5d4 [area_clear]=82c604 [area_title0]=82c306 [area_title]=82c34c
  [knife_frame]=82a2b2 [knife_hit]=829bd7 [knife_flight]=82d908 [knife_drop]=82d805 [knife_item]=82d696
  [knife_picked]=82d714 [pickup_frame]=82a2b2 [pickup_hit]=829bd7 [pickup_drop]=82d805 [pickup_item]=82d696
  [pickup_picked]=82d714 [level_paths]=82967d [toss_player]=82a2b2 [toss_frame]=818af0
  [weapon_frame]=82a2b2 [weapon_hit]=829bd7 [weapon_drop]=82d805 [weapon_item]=82d696 )
# later-stage recordings (docs/m3_census.md): every tools/harness/check_lists/*.lst, one
# "<kind>/<session> <entry>" a line under captures/m3 (# comments), each added once it compares
# at 100%; a branch adds its own list file
M3=()
for f in "$P"/tools/harness/check_lists/*.lst; do
  [ -f "$f" ] || continue
  while read -r a b _; do
    [ -n "$a" ] && [ "${a#\#}" = "$a" ] && M3+=("$a $b")
  done < "$f"
done
FC=${FC_OUT:-$P/out/harness/frame_check}
bash "$P/tools/harness/run_frame_check.sh" "$P/captures/rec2/thug_frame/s2p_3" 818af0 0 > /dev/null 2>&1   # build once
out=$(mktemp)
# one task a line: label, capture dir, entry
{
for r in "${!ENTRY[@]}"; do
  for d in "$P"/captures/rec2/$r/s*; do
    [ -f "$d/calls_${ENTRY[$r]}.txt" ] && echo "$r $d ${ENTRY[$r]}"
  done
done
for m in "${M3[@]}"; do
  set -- $m
  d=$P/captures/m3/$1
  [ -f "$d/calls_$2.txt" ] && echo "m3_${1%%/*} $d $2"
done
} | xargs -P "${JOBS:-1}" -L 1 bash -c \
  'printf "%-14s %-6s %s\n" "$0" "$(basename "$1")" "$("'"$FC"'" "'"$P"'/rom/ff2.sfc" "$1" "$2" 0 2>&1 | grep "calls:")"' > "$out"
sort "$out"
# fails when any recording has a compared call that differs
fail=0
grep -v -e "(100.00%)" -e " 0 compared" "$out" > /dev/null && fail=1
rm -f "$out"
exit $fail
