"""Whole-map renders of FF2's areas after stage 1, built from the ROM.

usage: python3 -I measure_stages.py <ff2 rom> - <out dir> --moments [<moments table>] [--areas 3-22]
  -               a placeholder (the position is kept for the command line's shape)
  --areas 3-22    which areas
  --moments [<moments table>]
                  each area's whole map rendered from its recorded map-dump moment
                  (tools/rombuild/recorded/a_stage.tsv or the table given), work RAM, VRAM and CGRAM built
                  from the ROM (render_area_map.py --rom), the play screens' character bases (0, 0); writes
                  maps/area<NN>/ bg0_map.png, bg0_prio.png, bg1_map.png, bg1_prio.png, layout.txt and
                  meta.json
"""
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def maps_rom_step(rom_path, out, areas, table=None):
    """--moments: each area's map renders from its recorded map-dump moment, built from the ROM."""
    sys.path.insert(0, os.path.join(HERE, "..", "rombuild"))
    import grp_a_stage as gs
    t = gs.load(table or gs.TABLE)
    chr0, chr1 = 0, 0                               # the play screens' BG1 / BG2 character bases
    for a in areas:
        name = next((n for n, m in t.items() if m["area"] == a and m.get("cam")), None)
        if name is None:
            print(f"area {a}: no moment")
            continue
        d = os.path.join(out, "maps", f"area{a:02d}")
        os.makedirs(d, exist_ok=True)
        cmd = [sys.executable, "-I", os.path.join(HERE, "render_area_map.py"), "--rom", rom_path, name, name, d,
               "--chr0", str(chr0), "--chr1", str(chr1)] + (["--table", table] if table else [])
        txt = subprocess.run(cmd, capture_output=True, text=True)
        if txt.returncode:
            print(txt.stderr)
            raise SystemExit(f"area {a}: render_area_map failed")
        json.dump(dict(chr0=chr0, chr1=chr1), open(os.path.join(d, "meta.json"), "w"))
        print(f"area {a}: moment {name}\n   " + open(os.path.join(d, "layout.txt")).read().rstrip("\n").replace("\n", "\n   "))


def main():
    args = sys.argv[1:]
    rom_path, _, out = args[:3]
    opts, cur = {}, None
    for v in args[3:]:
        if v.startswith("--"):
            cur = opts.setdefault(v, [])
        elif cur is not None:
            cur.append(v)
    if "--moments" not in opts:
        raise SystemExit(__doc__)
    lo, hi = (opts.get("--areas") or ["3-22"])[0].split("-")
    areas = list(range(int(lo), int(hi) + 1))
    os.makedirs(out, exist_ok=True)
    maps_rom_step(rom_path, out, areas, (opts["--moments"] or [None])[0])


if __name__ == "__main__":
    main()
