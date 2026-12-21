#!/usr/bin/env bash
# Build and run the coin-op shell's PC unit test, and check the shell compiles
# for the 68000 with the sandbox's flags (no library calls).
set -euo pipefail
P=$(cd "$(dirname "$0")/../.." && pwd)
O=$P/out/arcade
mkdir -p "$O"
gcc -std=c99 -O2 -Wall -Wextra -o "$O/shell_test" "$P/tools/arcade/shell_test.c" \
  "$P/game/arcade/shell.c" "$P/game/arcade/select.c"
"$O/shell_test"
gcc -std=c99 -O2 -Wall -Wextra -o "$O/test_menu_test" "$P/tools/arcade/test_menu_test.c" "$P/game/arcade/test_menu.c"
"$O/test_menu_test"
CF="-m68000 -mstrict-align -fno-store-merging -fno-expensive-optimizations -O3 -ffreestanding -fno-builtin -nostdlib -fomit-frame-pointer -Wall"
for f in shell select test_menu; do m68k-linux-gnu-gcc $CF -c -o "$O/$f.o" "$P/game/arcade/$f.c"; done
undef=$(m68k-linux-gnu-nm "$O/shell.o" "$O/select.o" "$O/test_menu.o" | grep " U " | grep -v "select_" || true)
if [ -n "$undef" ]; then echo "68000 build calls out: $undef"; exit 1; fi
echo "68000 build: no library calls"
