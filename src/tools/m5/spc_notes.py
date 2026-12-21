#!/usr/bin/env python3
"""Single notes of FF2's instruments on the real S-DSP emulation (libgme): a test .spc made
from the driver ARAM rebuilt from the ROM (samples, sample directory, instrument table) and a
small SPC700 program at $0200 that keys DSP voice 0 once per note (pitch, ADSR, key-on, then
at the gate's end GAIN $A0 | release, as tools/m5/snes_dsp.py models the driver's release,
then key-off). No echo, no other voice. The notes are the ones tools/m5/fmfit.py fitted
(out/m5/fmfit/<prog>.json), so the libgme notes, the S-DSP model's notes and the FM patches'
notes are the same keys, gates and releases.

Per program it writes <out>/<prog>.spc, <prog>_gme.wav (the notes, each normalized, 0.25 s
apart, as fmfit.wav lays them out) and prints the model's and the fitted patch's cost against
the libgme notes (tools/m5/fmfit.py cost: timbre dB, envelope dB).

usage: spc_notes.py <rom.sfc> <fmfit dir> <out dir> <prog>[,<prog>...]
"""
import json
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import capsnes_seq as cs  # noqa: E402
import fmfit  # noqa: E402
import gme_solo  # noqa: E402
import snes_dsp as sd  # noqa: E402

CODE = 0x0200
WAIT = 0x1F00          # wait routine: Y = number of 10 ms timer 0 ticks
TICK = 0.01
LEAD = 0.2             # silence before the first note
GAP = 0.05             # after each note's key-off


def mov(dp, v):
    return bytes([0x8F, v & 255, dp])


def dsp(reg, v):
    return mov(0xF2, reg) + mov(0xF3, v)


def wait(seconds):
    n = int(round(seconds / TICK))
    b = b''
    while n > 0:
        k = min(255, n)
        b += bytes([0x8D, k, 0x3F, WAIT & 255, WAIT >> 8])
        n -= k
    return b


def build_spc(ram, ins, notes):
    """The .spc bytes and each note's key-on time in seconds from the start of play."""
    code = mov(0xFA, 80) + mov(0xF1, 0x01) + wait(LEAD)
    t, starts = LEAD, []
    for nt in notes:
        step = max(1, min(0x3FFF, int(sd.pitch_ratio(ins, nt['key']) * 4096)))
        code += dsp(0x5C, 0) + dsp(0x02, step & 255) + dsp(0x03, step >> 8)
        code += dsp(0x05, ins['adsr1']) + dsp(0x06, ins['adsr2']) + dsp(0x07, ins['gain'])
        code += dsp(0x4C, 0x01)
        starts.append(t)
        code += wait(nt['gate'])
        code += dsp(0x05, ins['adsr1'] & 0x7F) + dsp(0x07, 0xA0 | (nt['rel'] & 31))
        code += wait(fmfit.TAIL) + dsp(0x5C, 0x01) + wait(GAP)
        t += nt['gate'] + fmfit.TAIL + GAP
    code += bytes([0x2F, 0xFE])
    if CODE + len(code) > WAIT:
        raise ValueError('test program too long')
    m = bytearray(ram)
    m[CODE:CODE + len(code)] = code
    # E4 FD: mov a,$FD (timer 0 count, cleared by the read); F0 FC: beq back; DC: dec y;
    # D0 F9: bne back to the read; 6F: ret
    m[WAIT:WAIT + 8] = bytes([0xE4, 0xFD, 0xF0, 0xFC, 0xDC, 0xD0, 0xF9, 0x6F])
    m[0xF0:0x100] = bytes([0x0A, 0x00, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0])
    regs = bytearray(128)
    regs[0x00] = regs[0x01] = 0x3F                 # voice 0 volume
    regs[0x04] = ins['srcn']
    regs[0x0C] = regs[0x1C] = 0x7F                 # main volume
    regs[0x5D] = cs.FF2['dir'] >> 8
    regs[0x6C] = 0x20                              # echo writes off, not muted
    regs[0x6D] = 0xFF
    hdr = bytearray(0x100)
    hdr[0:33] = b'SNES-SPC700 Sound File Data v0.30'
    hdr[33:35] = b'\x1a\x1a'
    hdr[35] = 27
    hdr[36] = 30
    struct.pack_into('<H', hdr, 0x25, CODE)
    hdr[0x2A] = 0x02
    hdr[0x2B] = 0xEF
    return bytes(hdr + m + regs + bytes(64) + bytes(64)), starts, t


def split(y, starts, notes, sr):
    """Each note from its key-on (onset found within +-30 ms of the scheduled time)."""
    out = []
    for t0, nt in zip(starts, notes):
        a = int((t0 - 0.03) * sr)
        b = int((t0 + 0.03) * sr)
        seg = np.abs(y[max(0, a):b])
        thr = seg.max() * 0.05 if len(seg) else 0
        on = a + int(np.argmax(seg > thr)) if thr > 0 else int(t0 * sr)
        n = int((nt['gate'] + fmfit.TAIL) * sr)
        out.append(np.pad(y[on:on + n], (0, max(0, n - len(y[on:on + n])))))
    return out


def main():
    a = sys.argv[1:]
    rom = open(a[0], 'rb').read()
    fit, out = a[1], a[2]
    progs = [int(x) for x in a[3].split(',')]
    os.makedirs(out, exist_ok=True)
    ram = sd.aram_from_rom(rom)
    ins = cs.instruments(ram, cs.locate(ram))
    for p in progs:
        rec = json.load(open(os.path.join(fit, f'{p}.json')))
        notes = rec['notes']
        spc, starts, total = build_spc(ram, ins[p], notes)
        sp = os.path.join(out, f'{p}.spc')
        open(sp, 'wb').write(spc)
        y = gme_solo.render(sp, total + 0.5)
        gme = split(y, starts, notes, gme_solo.SR)
        model = [sd.render(ram, ins[p], nt['key'], nt['gate'], nt['rel'], max_s=nt['gate'] + fmfit.TAIL,
                           tail_db=-200) for nt in notes]
        model = [np.pad(m, (0, max(0, len(g) - len(m))))[:len(g)] for m, g in zip(model, gme)]
        fm = fmfit.render_fm([rec['patch']], notes)[0]
        tg = [fmfit.features(g, gme_solo.SR, nt) for g, nt in zip(gme, notes)]
        cm = [fmfit.cost(t, fmfit.features(m, sd.FS, nt)) for t, m, nt in zip(tg, model, notes)]
        cf = [fmfit.cost(t, fmfit.features(f, fmfit.YSR, nt)) for t, f, nt in zip(tg, fm, notes)]
        fmfit.wav(os.path.join(out, f'{p}_gme.wav'), gme, gme_solo.SR)
        mm = np.mean(cm, axis=0)
        mf = np.mean(cf, axis=0)
        pk = 20 * np.log10(max(float(np.abs(g).max()) for g in gme) + 1e-12)
        print(f"prog {p}: keys {[n['key'] for n in notes]} libgme peak {pk:.1f} dBFS; "
              f"model vs libgme cost {mm[0]:.2f} (timbre {mm[1]:.2f}, env {mm[2]:.2f}); "
              f"fitted vs libgme {mf[0]:.2f} (timbre {mf[1]:.2f}, env {mf[2]:.2f}); "
              f"fitted vs model {rec['cost']}", flush=True)


if __name__ == '__main__':
    main()
