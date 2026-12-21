"""Run a converter with every open of a recording refused (development only): proves a ROM mode reads no capture.

usage: python3 -I tools/rombuild/d_guard.py <converter.py> <its arguments...>

An audit hook raises PermissionError on opening any path under captures/ or the recording folders of out/
(ff2_title, pres, m3b_pres, stage1_maps, stage_budget, ff2_intro); the converter runs as __main__ otherwise.
"""
import os
import runpy
import sys

RECORDINGS = ("captures/", "out/ff2_title", "out/pres", "out/m3b_pres", "out/stage1_maps", "out/stage_budget",
              "out/ff2_intro")


def hook(event, args):
    if event == "open" and isinstance(args[0], (str, bytes)):
        p = os.path.abspath(args[0] if isinstance(args[0], str) else args[0].decode())
        if any(("/" + r) in p for r in RECORDINGS):
            raise PermissionError("a recording opened: " + p)


def main():
    sys.addaudithook(hook)
    script = sys.argv[1]
    sys.argv = sys.argv[1:]
    sys.path.insert(0, os.path.dirname(os.path.abspath(script)))
    runpy.run_path(script, run_name="__main__")


if __name__ == "__main__":
    main()
