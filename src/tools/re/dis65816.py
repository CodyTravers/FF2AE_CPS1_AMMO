"""65816 disassembler for LoROM SNES images, guided by a Mesen2 execution trace.

usage: python3 -I dis65816.py <rom> <exec.tsv> <start hex> <end hex> [out]
       python3 -I dis65816.py --follow <rom> <exec.tsv> <region lo> <region hi> <entry>... [-o out]
         (recursive descent from the entries inside the region; calls leaving it are listed)

exec.tsv (tools/capture/trace_exec.lua) gives, for each executed address, the
processor status P (M = bit 5: 8-bit accumulator, X = bit 4: 8-bit index), the
direct page D and the run count. Where an address was never executed, M/X are
carried forward from the previous instruction and updated by REP/SEP.
Direct-page operands are shown as object fields (obj+$xx) when D was a slot
base (D >= $1000) at that instruction.

Output stays outside git: it is derived from the game ROM.
"""
import sys

MODES = {
    # name: (operand bytes or a size rule, format)
    "imp": (0, ""), "acc": (0, "A"), "immM": ("M", "#${v}"), "immX": ("X", "#${v}"),
    "imm8": (1, "#${v}"), "imm16": (2, "${v}"),
    "dp": (1, "{dp}"), "dpx": (1, "{dp},X"), "dpy": (1, "{dp},Y"),
    "dpi": (1, "({dp})"), "dpix": (1, "({dp},X)"), "dpiy": (1, "({dp}),Y"),
    "dpil": (1, "[{dp}]"), "dpily": (1, "[{dp}],Y"),
    "abs": (2, "${v}"), "absx": (2, "${v},X"), "absy": (2, "${v},Y"),
    "long": (3, "${v}"), "longx": (3, "${v},X"),
    "absi": (2, "(${v})"), "absix": (2, "(${v},X)"), "absil": (2, "[${v}]"),
    "sr": (1, "${v},S"), "sriy": (1, "(${v},S),Y"),
    "rel": (1, "{t}"), "rell": (2, "{t}"), "blk": (2, "${v}"),
}

OPS = """BRK imm8|ORA dpix|COP imm8|ORA sr|TSB dp|ORA dp|ASL dp|ORA dpil|PHP imp|ORA immM|ASL acc|PHD imp|TSB abs|ORA abs|ASL abs|ORA long|
BPL rel|ORA dpiy|ORA dpi|ORA sriy|TRB dp|ORA dpx|ASL dpx|ORA dpily|CLC imp|ORA absy|INC acc|TCS imp|TRB abs|ORA absx|ASL absx|ORA longx|
JSR abs|AND dpix|JSL long|AND sr|BIT dp|AND dp|ROL dp|AND dpil|PLP imp|AND immM|ROL acc|PLD imp|BIT abs|AND abs|ROL abs|AND long|
BMI rel|AND dpiy|AND dpi|AND sriy|BIT dpx|AND dpx|ROL dpx|AND dpily|SEC imp|AND absy|DEC acc|TSC imp|BIT absx|AND absx|ROL absx|AND longx|
RTI imp|EOR dpix|WDM imm8|EOR sr|MVP blk|EOR dp|LSR dp|EOR dpil|PHA imp|EOR immM|LSR acc|PHK imp|JMP abs|EOR abs|LSR abs|EOR long|
BVC rel|EOR dpiy|EOR dpi|EOR sriy|MVN blk|EOR dpx|LSR dpx|EOR dpily|CLI imp|EOR absy|PHY imp|TCD imp|JML long|EOR absx|LSR absx|EOR longx|
RTS imp|ADC dpix|PER rell|ADC sr|STZ dp|ADC dp|ROR dp|ADC dpil|PLA imp|ADC immM|ROR acc|RTL imp|JMP absi|ADC abs|ROR abs|ADC long|
BVS rel|ADC dpiy|ADC dpi|ADC sriy|STZ dpx|ADC dpx|ROR dpx|ADC dpily|SEI imp|ADC absy|PLY imp|TDC imp|JMP absix|ADC absx|ROR absx|ADC longx|
BRA rel|STA dpix|BRL rell|STA sr|STY dp|STA dp|STX dp|STA dpil|DEY imp|BIT immM|TXA imp|PHB imp|STY abs|STA abs|STX abs|STA long|
BCC rel|STA dpiy|STA dpi|STA sriy|STY dpx|STA dpx|STX dpy|STA dpily|TYA imp|STA absy|TXS imp|TXY imp|STZ abs|STA absx|STZ absx|STA longx|
LDY immX|LDA dpix|LDX immX|LDA sr|LDY dp|LDA dp|LDX dp|LDA dpil|TAY imp|LDA immM|TAX imp|PLB imp|LDY abs|LDA abs|LDX abs|LDA long|
BCS rel|LDA dpiy|LDA dpi|LDA sriy|LDY dpx|LDA dpx|LDX dpy|LDA dpily|CLV imp|LDA absy|TSX imp|TYX imp|LDY absx|LDA absx|LDX absy|LDA longx|
CPY immX|CMP dpix|REP imm8|CMP sr|CPY dp|CMP dp|DEC dp|CMP dpil|INY imp|CMP immM|DEX imp|WAI imp|CPY abs|CMP abs|DEC abs|CMP long|
BNE rel|CMP dpiy|CMP dpi|CMP sriy|PEI dpi|CMP dpx|DEC dpx|CMP dpily|CLD imp|CMP absy|PHX imp|STP imp|JML absil|CMP absx|DEC absx|CMP longx|
CPX immX|SBC dpix|SEP imm8|SBC sr|CPX dp|SBC dp|INC dp|SBC dpil|INX imp|SBC immM|NOP imp|XBA imp|CPX abs|SBC abs|INC abs|SBC long|
BEQ rel|SBC dpiy|SBC dpi|SBC sriy|PEA imm16|SBC dpx|INC dpx|SBC dpily|SED imp|SBC absy|PLX imp|XCE imp|JSR absix|SBC absx|INC absx|SBC longx"""
TABLE = [tuple(e.split()) for e in OPS.replace("\n", "").split("|")]
assert len(TABLE) == 256


def rom_offset(addr):
    bank, off = (addr >> 16) & 0x7F, addr & 0xFFFF
    if off < 0x8000:
        raise ValueError(f"not ROM: {addr:06x}")
    return bank * 0x8000 + (off - 0x8000)


def load_trace(path):
    info = {}
    for line in open(path).read().splitlines()[1:]:
        f = line.split("\t")
        info[int(f[0], 16)] = dict(count=int(f[1]), p=int(f[2]), d=int(f[4], 16) if len(f) > 4 else 0)
    return info


def disassemble(rom, trace, start, end):
    out = []
    pc = start
    m8, x8 = True, True
    targets = set()
    lines = []
    while pc < end:
        t = trace.get(pc)
        if t and t["p"] >= 0:
            m8, x8 = bool(t["p"] & 0x20), bool(t["p"] & 0x10)
        op = rom[rom_offset(pc)]
        mn, mode = TABLE[op]
        size_rule, fmt = MODES[mode]
        n = (1 if m8 else 2) if size_rule == "M" else (1 if x8 else 2) if size_rule == "X" else size_rule
        raw = rom[rom_offset(pc):rom_offset(pc) + 1 + n]
        v = int.from_bytes(raw[1:], "little") if n else 0
        text = fmt
        tgt = None
        if mode == "rel":
            tgt = (pc & 0xFF0000) | ((pc + 2 + (v - 256 if v > 127 else v)) & 0xFFFF)
        elif mode == "rell":
            tgt = (pc & 0xFF0000) | ((pc + 3 + (v - 65536 if v > 32767 else v)) & 0xFFFF)
        if tgt is not None:
            targets.add(tgt)
            text = text.replace("{t}", f"L{tgt:06x}")
        if mn in ("JSR", "JMP") and mode == "abs":
            targets.add((pc & 0xFF0000) | v)
        if "{dp}" in text:
            d = t["d"] if t else 0
            text = text.replace("{dp}", f"obj+${v:02x}" if d >= 0x1000 else f"${v:02x}")
        text = text.replace("{v}", f"{v:0{2 * n}x}" if n else "")
        lines.append((pc, raw, mn, text, t["count"] if t else 0, m8, x8))
        if mn == "REP":
            m8 = m8 and not (v & 0x20)
            x8 = x8 and not (v & 0x10)
        elif mn == "SEP":
            m8 = m8 or bool(v & 0x20)
            x8 = x8 or bool(v & 0x10)
        pc += 1 + n
    for pc, raw, mn, text, cnt, m8, x8 in lines:
        if pc in targets:
            out.append(f"L{pc:06x}:")
        flag = ("m" if m8 else "M") + ("x" if x8 else "X")
        runs = f"{cnt:7d}" if cnt else "      ."
        out.append(f"  {pc:06x} {raw.hex():<8} {flag} {runs}  {mn} {text}".rstrip())
    return out




# ---------------------------------------------------------------------------
# Recursive descent: follow code from entry points, resolving jump tables.

STOP = {"RTS", "RTL", "RTI", "STP", "BRA", "BRL", "JMP", "JML"}


def decode_at(rom, pc, m8, x8):
    op = rom[rom_offset(pc)]
    mn, mode = TABLE[op]
    size_rule, _ = MODES[mode]
    n = (1 if m8 else 2) if size_rule == "M" else (1 if x8 else 2) if size_rule == "X" else size_rule
    raw = rom[rom_offset(pc):rom_offset(pc) + 1 + n]
    v = int.from_bytes(raw[1:], "little") if n else 0
    return mn, mode, n, raw, v


def read_table(rom, base, known_code, limit=64):
    """Word table at `base` (same bank). Stops at an entry outside $8000-$FFFF,
    or when the table runs into code already known or into its own lowest target."""
    entries = []
    lowest = 0xFFFF
    for i in range(limit):
        a = base + 2 * i
        if (a & 0xFFFF) >= lowest or a in known_code:
            break
        w = int.from_bytes(rom[rom_offset(a):rom_offset(a) + 2], "little")
        if w < 0x8000:
            break
        entries.append((base & 0xFF0000) | w)
        lowest = min(lowest, w)
    return entries


def follow(rom, trace, entries, region):
    """Return (code: pc -> (mn, mode, n, raw, v, m8, x8), tables: base -> targets,
    external: set of call targets outside `region`)."""
    lo, hi = region
    code, tables, external = {}, {}, set()
    work = [(e, True, True) for e in entries]
    while work:
        pc, m8, x8 = work.pop()
        while True:
            if not (lo <= pc < hi) or (pc & 0xFFFF) < 0x8000:
                external.add(pc)
                break
            if pc in code:
                break
            t = trace.get(pc)
            if t and t["p"] >= 0:
                m8, x8 = bool(t["p"] & 0x20), bool(t["p"] & 0x10)
            mn, mode, n, raw, v = decode_at(rom, pc, m8, x8)
            code[pc] = (mn, mode, n, raw, v, m8, x8)
            nxt = pc + 1 + n
            bank = pc & 0xFF0000
            if mn == "REP":
                m8, x8 = m8 and not (v & 0x20), x8 and not (v & 0x10)
            elif mn == "SEP":
                m8, x8 = m8 or bool(v & 0x20), x8 or bool(v & 0x10)
            if mode == "rel":
                work.append((bank | ((nxt + (v - 256 if v > 127 else v)) & 0xFFFF), m8, x8))
            elif mode == "rell":
                work.append((bank | ((nxt + (v - 65536 if v > 32767 else v)) & 0xFFFF), m8, x8))
            elif mn in ("JSR", "JMP") and mode == "abs":
                work.append((bank | v, m8, x8))
            elif mn in ("JSL", "JML") and mode == "long":
                tgt = v | 0x800000 if v < 0x400000 else v
                if lo <= tgt < hi:
                    work.append((tgt, m8, x8))
                else:
                    external.add(tgt)
            elif mode == "absix" and v < 0x8000:
                external.add(("indirect via RAM table", pc, v))
            elif mode == "absix":
                tab = read_table(rom, bank | v, code)
                tables[bank | v] = tab
                for tgt in tab:
                    work.append((tgt, m8, x8))
            if mn in STOP:
                break
            pc = nxt
    return code, tables, external


def listing(code, tables, trace, labels=None):
    labels = labels or {}
    targets = set()
    for pc, (mn, mode, n, raw, v, m8, x8) in code.items():
        nxt = pc + 1 + n
        if mode == "rel":
            targets.add((pc & 0xFF0000) | ((nxt + (v - 256 if v > 127 else v)) & 0xFFFF))
        elif mode == "rell":
            targets.add((pc & 0xFF0000) | ((nxt + (v - 65536 if v > 32767 else v)) & 0xFFFF))
        elif mn in ("JSR", "JMP") and mode == "abs":
            targets.add((pc & 0xFF0000) | v)
    for tab in tables.values():
        targets.update(tab)
    rows = []
    for base, tab in tables.items():
        rows.append((base, [f"T{base:06x}:   ; jump table, {len(tab)} entries"] +
                     [f"  {base + 2 * i:06x}  .dw L{t:06x}   ; index {2 * i}" for i, t in enumerate(tab)]))
    for pc, (mn, mode, n, raw, v, m8, x8) in code.items():
        t = trace.get(pc)
        _, fmt = MODES[mode]
        text = fmt
        nxt = pc + 1 + n
        if mode == "rel":
            text = text.replace("{t}", f"L{(pc & 0xFF0000) | ((nxt + (v - 256 if v > 127 else v)) & 0xFFFF):06x}")
        elif mode == "rell":
            text = text.replace("{t}", f"L{(pc & 0xFF0000) | ((nxt + (v - 65536 if v > 32767 else v)) & 0xFFFF):06x}")
        if "{dp}" in text:
            d = t["d"] if t else 0x1000
            text = text.replace("{dp}", f"obj+${v:02x}" if d >= 0x1000 else f"${v:02x}")
        text = text.replace("{v}", f"{v:0{2 * n}x}" if n else "")
        if mn in ("JSR", "JMP") and mode == "abs":
            text = f"L{(pc & 0xFF0000) | v:06x}"
        cnt = t["count"] if t else 0
        flag = ("m" if m8 else "M") + ("x" if x8 else "X")
        lines = []
        if pc in targets:
            lines.append(f"L{pc:06x}:" + (f"   ; {labels[pc]}" if pc in labels else ""))
        lines.append(f"  {pc:06x} {raw.hex():<8} {flag} {cnt if cnt else '.':>7}  {mn} {text}".rstrip())
        rows.append((pc, lines))
    rows.sort()
    return [l for _, ls in rows for l in ls]


if __name__ == "__main__":
    if sys.argv[1] == "--follow":
        args = sys.argv[2:]
        out = None
        if "-o" in args:
            i = args.index("-o")
            out = args[i + 1]
            args = args[:i] + args[i + 2:]
        rom = open(args[0], "rb").read()
        trace = load_trace(args[1])
        lo, hi = int(args[2], 16), int(args[3], 16)
        code, tables, external = follow(rom, trace, [int(a, 16) for a in args[4:]], (lo, hi))
        lines = listing(code, tables, trace)
        ext = sorted(e for e in external if isinstance(e, int))
        ind = sorted((e for e in external if not isinstance(e, int)), key=str)
        lines += ["", f"; {len(code)} instructions; calls and jumps out of the region:"]
        lines += [f";   {e:06x}" for e in ext] + [f";   {e[0]} at {e[1]:06x} (${e[2]:04x})" for e in ind]
    else:
        rom = open(sys.argv[1], "rb").read()
        trace = load_trace(sys.argv[2])
        lines = disassemble(rom, trace, int(sys.argv[3], 16), int(sys.argv[4], 16))
        out = sys.argv[5] if len(sys.argv) > 5 else None
    text = "\n".join(lines) + "\n"
    if out:
        open(out, "w").write(text)
    else:
        sys.stdout.write(text)
