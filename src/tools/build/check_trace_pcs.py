#!/usr/bin/env python3
"""check_trace_pcs.py <main.c> <later.c>: every FF2 pc that game/sandbox/main.c's sandbox_hook or later.c's
later_trace tests must be a case of sandbox_trace's switch (main.c), which returns at once for any other pc;
exit 1 naming the missing ones (tools/build/build_sandbox.sh runs it before compiling). The engine's list of those
pcs (game/engine/trace_pcs.h, next to main.c's folder: on the 68000 only they are traced) must equal the cases."""
import os
import re
import sys


def body(text, head):
    """the source of the first function whose definition line matches head, braces balanced"""
    m = re.search(head, text)
    if not m:
        return None
    i = text.index("{", m.end())
    depth = 0
    for j in range(i, len(text)):
        depth += {"{": 1, "}": -1}.get(text[j], 0)
        if depth == 0:
            return text[i:j + 1]
    return None


main_c, later_c = (open(p).read() for p in sys.argv[1:3])
pcs = lambda s: {int(x, 16) for x in re.findall(r"\b0x(8[0-9A-Fa-f]{5})\b", s or "")}
hook = body(main_c, r"void sandbox_hook\(uint32_t pc, uint16_t a\)")
trace = body(main_c, r"static void sandbox_trace\(uint32_t pc, uint16_t a\)")
later = body(later_c, r"static void later_trace\(uint32_t pc, uint16_t a\)\s*\n\{")
if hook is None or trace is None:                  # a main.c from before the split: nothing to check
    print("check_trace_pcs: no sandbox_hook / sandbox_trace split in " + sys.argv[1])
    sys.exit(0)
cases = {int(x, 16) for x in re.findall(r"case 0x([0-9A-Fa-f]+):", trace)}
missing = sorted((pcs(hook) | pcs(later)) - cases)
if missing:
    sys.exit("check_trace_pcs: sandbox_trace returns before handling " + " ".join(f"${p:06X}" for p in missing))
tp = os.path.join(os.path.dirname(os.path.abspath(sys.argv[1])), "..", "engine", "trace_pcs.h")
if os.path.exists(tp):
    listed = {int(x, 16) for x in re.findall(r"X\(0x([0-9A-Fa-f]+)\)", open(tp).read())}
    if listed != cases:
        sys.exit("check_trace_pcs: game/engine/trace_pcs.h and sandbox_trace differ: " +
                 " ".join(f"${p:06X}" for p in sorted(listed ^ cases)))
print(f"check_trace_pcs: {len(cases)} pcs, every one sandbox_hook / later_trace tests" +
      (", the same as trace_pcs.h" if os.path.exists(tp) else ""))
