#!/usr/bin/env bash
# build.sh: the FF2 Arcade Edition ROM sets from the user's own Final Fight 2 (USA) SNES ROM.
# Reads FF2AE_IN/ff2.sfc (default /in/ff2.sfc) and, when present, FF2AE_IN/megaman.zip (a MAME megaman set: only its
# ten PLD files are used, for the MAME set); writes FF2AE_OUT (default /out):
#   MAME/roms/megaman.zip, MAME/plugins/ff2ae/       the MAME 0.264 set (megaman board) and the 3-player plugin
#   HBMAME/roms/ff2ae.zip                            the HBMAME set (ff2ae driver entry)
#   MiSTer/_Arcade/<title>.mra, MiSTer/games/mame/ff2ae.zip   for the JTCPS1 core (core not included)
#   Darksoft/games/ff2ae/                            the Darksoft CPS-1 Multi game folder
#   SHA256SUMS.txt                                   every output file's SHA-256, compared with expected_hashes.txt
# FF2AE_SRC: the FF2AE game sources and tools (default /opt/ff2ae); FF2AE_WORK: a work folder kept after the run
# (default: a temporary one, removed).
# Exit: 0 built and every file matches the official build; 2 ROM refused; 3 built but some file differs; else a failure.
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd)
SRC=${FF2AE_SRC:-/opt/ff2ae}; IN=${FF2AE_IN:-/in}; OUT=${FF2AE_OUT:-/out}
W=${FF2AE_WORK:-}
if [ -z "$W" ]; then W=$(mktemp -d); trap 'rm -rf "$W"' EXIT; fi
TITLE="Final Fight 2 Arcade Edition (CPS-1)"
step() { echo "== $* ($(date -u +%T))"; }
log_fail() { echo "FAILED: $1 (last lines of $2):" >&2; tail -20 "$2" >&2; exit 1; }

step "check the ROM"
T=$W/tree; rm -rf "$T"; mkdir -p "$T/rom"
python3 -I "$H/check_rom.py" "$IN/ff2.sfc" "$T/rom/ff2.sfc" || exit $?
[ -d "$OUT" ] || { echo "no output folder $OUT (mount one at /out)" >&2; exit 1; }

PLDS=""
if [ -f "$IN/megaman.zip" ]; then
  step "PLDs from megaman.zip"
  if python3 -I - "$IN/megaman.zip" "$W/plds.zip" <<'EOF'
import sys, zipfile, zlib
WANT = {"buf1": "eb122de7", "ioa1": "59c7ee3b", "prg1": "f1129744", "rom1": "41dc73b9", "sou1": "84f4b2fe",
        "rcm63b.1a": "84acd494", "iob1.12d": "3abc0700", "bprg1.11d": "31793da7", "ioc1.ic7": "a399772d",
        "c632.ic1": "0fbd9270"}   # MAME 0.264 cps1.cpp ROM_START( megaman )
try:
    z = zipfile.ZipFile(sys.argv[1])
    have = {i.filename: z.read(i) for i in z.infolist() if i.filename in WANT}
except (OSError, zipfile.BadZipFile) as e:
    sys.exit(f"megaman.zip unreadable ({e}): MAME set without PLDs")
bad = [n for n in WANT if n not in have or f"{zlib.crc32(have[n]) & 0xFFFFFFFF:08x}" != WANT[n]]
if bad:
    sys.exit(f"megaman.zip lacks or has other PLDs ({', '.join(bad)}): MAME set without PLDs")
with zipfile.ZipFile(sys.argv[2], "w") as o:
    for n in WANT:
        o.writestr(n, have[n])
print("PLDs ok (10, CRCs as MAME 0.264)")
EOF
  then PLDS=$W/plds.zip; fi
else
  echo "note: no megaman.zip in the input folder: the MAME set is written without megaman's PLD files"
fi

step "copy the sources"
cp -a "$SRC/game" "$SRC/tools" "$T/"

step "assets (about 15 min)"
(cd "$T" && tools/build/build_assets.sh "$W/assets") > "$W/assets.log" 2>&1 || log_fail assets "$W/assets.log"

step "game program, sound, ROM set"
(cd "$T" && env EXTRA_CFLAGS="" SANDBOX_ASSETS="$W/assets" SANDBOX_BUILD="$W/b" SANDBOX_ROMS="$W/r" M5_GAME="$W/m5" \
  CPS1_PLDS="$PLDS" tools/build/build_sandbox.sh) > "$W/game.log" 2>&1 || log_fail game "$W/game.log"
grep -q "word / long accesses at odd displacements" "$W/game.log" && echo "warning: odd-address accesses (see $W/game.log)"
M=$W/r/megaman

step "pack the sets"
for d in MAME HBMAME MiSTer Darksoft; do rm -rf "${OUT:?}/$d"; done
rm -f "$OUT/SHA256SUMS.txt"
mkdir -p "$OUT/MAME/roms" "$OUT/MAME/plugins" "$OUT/HBMAME/roms" "$OUT/MiSTer/_Arcade" "$OUT/MiSTer/games/mame" \
  "$OUT/Darksoft/games" "$W/pk" "$W/hb"
(cd "$T" && python3 -I tools/build/pack_mister.py "$M" "$W/pk" ff2ae "$TITLE" > /dev/null)
cp "$W/pk/$TITLE.mra" "$OUT/MiSTer/_Arcade/"; cp "$W/pk/ff2ae.zip" "$OUT/MiSTer/games/mame/"
(cd "$T" && python3 -I tools/build/pack_darksoft.py "$M" "$OUT/Darksoft/games/ff2ae" > /dev/null)
(cd "$T" && python3 -I tools/hbmame/pack_hbmame.py "$M" "$W/hb/ff2ae" > "$W/hb/rom_start.txt")
python3 -I - "$M" "$OUT/MAME/roms/megaman.zip" "$W/hb/ff2ae" "$OUT/HBMAME/roms/ff2ae.zip" <<'EOF'
import os, sys, zipfile
for src, dst in ((sys.argv[1], sys.argv[2]), (sys.argv[3], sys.argv[4])):
    with zipfile.ZipFile(dst, "w", zipfile.ZIP_DEFLATED) as z:
        for n in sorted(os.listdir(src)):
            i = zipfile.ZipInfo(n, (1980, 1, 1, 0, 0, 0)); i.compress_type = zipfile.ZIP_DEFLATED
            i.external_attr = 0o644 << 16
            z.writestr(i, open(os.path.join(src, n), "rb").read())
EOF
cp -r "$T/tools/mame/plugins/ff2ae" "$OUT/MAME/plugins/"

step "hashes"
(cd "$OUT" && find . -type f ! -name SHA256SUMS.txt -print0 | LC_ALL=C sort -z | xargs -0 sha256sum | sed 's|  \./|  |') \
  > "$OUT/SHA256SUMS.txt"
python3 -I - "$H/expected_hashes.txt" "$OUT/SHA256SUMS.txt" "${PLDS:+plds}" <<'EOF'
import sys
def load(p):
    return {l[66:].rstrip("\n"): l[:64] for l in open(p) if l.strip() and not l.startswith("#")}
want, have, plds = load(sys.argv[1]), load(sys.argv[2]), sys.argv[3] == "plds"
if not plds:   # "#noplds <sha256>  <path>": the official file as written without megaman's PLDs
    want.update({l[8:].split("  ", 1)[1].rstrip("\n"): l[8:72] for l in open(sys.argv[1]) if l.startswith("#noplds ")})
bad = 0
for n in sorted(set(want) | set(have)):
    if want.get(n) == have.get(n):
        continue
    bad += 1
    why = "missing" if n not in have else "not in the official list" if n not in want else "differs"
    print(f"  {why}: {n}")
print(f"{len(have)} files; {sum(want.get(n) == h for n, h in have.items())} of {len(want)} official files match")
if bad:
    print("RESULT: DOES NOT MATCH the official build in the files listed above")
    sys.exit(3)
print("RESULT: every file matches the official build")
if not plds:
    print("note: MAME/roms/megaman.zip has no PLD files (no megaman.zip given): MAME needs them to start the set")
EOF
