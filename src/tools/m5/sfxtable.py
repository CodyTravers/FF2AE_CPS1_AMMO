#!/usr/bin/env python3
"""FF2's effects for the milestone 5 driver's effect table (tools/m5/z80/driver.c, command
$80 + effect number): each effect of FF2's effect list (ARAM $18A2) becomes
- an OKI effect: the kit's phrase for it (tools/m5/oki_conv.py: sfx_NN, or sfx_NN_vS for the
  voice set the game plays it with), its length in driver updates and the attenuation that
  restores its level against the drums (oki_conv.phrase_att); or
- an FM effect (oki_conv.FM_SFX: built only from pitched instruments): its voices arranged as
  FM streams (tools/m5/arrange.py) on the fitted patches (tools/m5/patches_fit.py), at most
  two (the driver's FM effect channels 7 and 6; an effect with more voices keeps the two with
  the most notes, the lowest-numbered voice first), each patch the effect's own copy with
  FF2's release time and sustain (fx_patch), and every operator muted at the effect's end
  (FF2's driver hands the voice back to the music there);
with FF2's priority byte. rompack.py places the table and the FM streams in the fixed area.
An OKI effect whose voice loops in FF2 (effect 68: voice 3 jumps from tick 102 back to 0, so FF2
plays it until the effects are stopped) gets 'loop': its period in driver updates, and the
driver starts the phrase again every period (looped OKI kind).

usage: sfxtable.py <rom.sfc> <kit dir> <out sfx.json>
"""
import copy
import json
import math
import os
import sys
import types

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arrange as ar  # noqa: E402
import capsnes_seq as cs  # noqa: E402
import fmfit  # noqa: E402
import oki_conv as oc  # noqa: E402
import snes_dsp as sd  # noqa: E402
from patches_fit import P as PF  # noqa: E402
from patches_fx import OFF as PX_OFF, P as PX  # noqa: E402

UPDATE_S = 64 * (1024 - 131) / 3579545.0
# programs without a fitted patch of their own: the fitted patch used for them meanwhile
STAND_IN = {8: 'fit_10', 38: 'fit_26'}
SET_OF_FM = {48: 21, 49: 21, 50: 21, 51: 21}
# effects whose release changes between notes (effect 12: rate 18, then 26, then 31): one patch
# per (program, release), each with that release's RR, switched where FF2's release command is
REL_SPLIT = {12}
VPROG = 1000            # virtual program: program + VPROG * (release + 1)
# attenuation (YM2151 TL steps, 0.75 dB) on one program's notes in an effect, for FF2's balance
# between the effect's voices (fitted patches are normalized to carrier TL 0): effect 12, the
# A-weighted RMS of each voice alone over the effect, FF2 (libgme, DSP voices 0 and 2: program
# 10 2.9 dB over program 9) against the driver model's channel (fx12_9 1.6 dB over fx12_10)
FX_PROG_ATT = {12: {9: 6}}
# effect voices played a second time on the driver's third FM effect channel (5), same patch and
# key, keyed in the same update, so the two add in phase: effect 12's program 10 voice (FF2's voice
# 5), whose layer sets the effect's level at carrier TL 0 (the YM2151 channel's ceiling). Against
# song 9's first 2.5 s, A-weighted (MAME): FF2 +4.9 dB, one stream +1.8 dB, doubled +3.8 dB
FX_DOUBLE = {12: (5,)}
# OKI attenuation steps added to an effect's phrase_att (about 3 dB each), from its level against
# the music at the same moment of FF2, A-weighted, against song 18's first 2.5 s that follows
# (FF2: libgme, song 18 started from the state at frame 2500; the story's laugh, 49, from the
# voice set 21 state at 2300 with $31, its thunder, 72, four calls each restarting it, from the
# voice set 23 state at 2401 with $48 at 2402, 2450, 2474, 2498, over 3.6 s): FF2 laugh -0.2 dB,
# thunder +1.3 dB. On the board's mix (a MiSTer, the attract with FF2's echo in both and song 18's
# drums re-levelled) at attenuation 0: laugh +1.8 dB, thunder +5.7 dB; so both at attenuation 1
# (49: phrase_att 2, 72: phrase_att 1)
OKI_ATT_TRIM = {49: -1}


# YM2151 release (RR, key scaling 0, MIDI 69): seconds from the key-off to -40 dB, measured on
# ymfm (out/m5/bin/ymnote): RR 5 1.445 s, each step half the time; RR 13-15 one 5 ms frame
RR_T40 = {rr: 1.445 * 2.0 ** (5 - rr) for rr in range(1, 13)}
RR_T40.update({13: 0.005, 14: 0.005, 15: 0.005})
EXP_STEPS_40DB = math.log(100) / math.log(256 / 255)   # S-DSP exponential decrease to -40 dB
CUT = 'fx_cut'          # every operator TL 127: the effect's sound stopped at its end


def ff2_release_t40(ins, p, rel):
    """Seconds to -40 dB of FF2's release: the voice's $1D rate, else the instrument's GAIN
    (an exponential decrease, $B8: rate 24; tools/m5/oki_conv.sfx_release)."""
    if rel is None:
        g = ins[p]['gain']
        rel = g & 31 if (g >> 5) == 5 else 31
    if not sd.PERIOD[rel]:
        return None                      # rate 0: the sound holds
    return EXP_STEPS_40DB * sd.PERIOD[rel] / sd.FS


def fx_patch(base, t40, hold):
    """An effect's copy of a fitted patch: the carriers' RR nearest FF2's release time (RR 0
    when FF2's release holds), and with hold (FF2's instrument sustains: ADSR SR 0, a looped
    sample) no second decay on any operator, so a long slurred note keeps sounding as FF2's
    does (effects 48-51: one key-on over 1.5-2.4 s)."""
    p = copy.deepcopy(base)
    rr = 0 if t40 is None else min(RR_T40, key=lambda r: abs(math.log(RR_T40[r] / t40)))
    for k, o in enumerate(p['ops']):
        if hold:
            o['d2r'] = 0
        if k in ar.CARRIERS[p['con']]:
            o['rr'] = rr
    return p


def holds(ram, ins, p):
    i = ins[p]
    return bool(i['adsr1'] & 0x80) and (i['adsr2'] & 31) == 0 and bool(cs.brr_decode(ram, i['sample'])[1])


def rel_split(trs):
    """Each voice's program changes rewritten as virtual programs (program, release): a 'prog'
    event before a note whose program or release differs from the last note's."""
    out = []
    for t in trs:
        if not t:
            out.append(t)
            continue
        ev, p, r, cur = [], None, None, None
        for e in t['events']:
            if e['k'] == 'prog':
                p = e['v']
                continue
            if e['k'] == 'release':
                r = e['v']
            if e['k'] == 'note' and p is not None:
                v = p + VPROG * (1 + (31 if r is None else r))
                if v != cur:
                    ev.append({'t': e['t'], 'k': 'prog', 'v': v})
                    cur = v
            ev.append(e)
        out.append(dict(t, events=ev))
    return out


def fm_effect(ram, ins, i, trs):
    voices = [(sum(1 for e in t['events'] if e['k'] == 'note'), v) for v, t in enumerate(trs)
              if t and any(e['k'] == 'note' for e in t['events'])]
    keep = sorted(v for _, v in sorted(voices, key=lambda x: (-x[0], x[1]))[:2])
    if i in REL_SPLIT:
        trs = rel_split(trs)
    progs = sorted({e['v'] for v in keep for e in trs[v]['events'] if e['k'] == 'prog'})
    real = {p: p % VPROG for p in progs}
    span = {}                            # (program, release) -> ticks of notes
    for v in keep:
        p = r = None
        for e in trs[v]['events']:
            if e['k'] == 'prog':
                p = e['v']
            elif e['k'] == 'release':
                r = e['v']
            elif e['k'] == 'note' and p is not None:
                span[(p, r)] = span.get((p, r), 0) + e['len']
    rel = {}                             # each program's release: the one over most of its notes' time
    for (p, r), n in sorted(span.items(), key=lambda kv: kv[1]):
        rel[p] = r
    if i in REL_SPLIT:
        rel = {p: p // VPROG - 1 for p in progs}
    # the effect's own fit (patches_fx: fx<i>_<program>) over the program's fit
    base = {p: (f'fx{i}_{real[p]}' if f'fx{i}_{real[p]}' in PX else f'fit_{real[p]}' if f'fit_{real[p]}' in PF
                else STAND_IN[real[p]]) for p in progs}
    names = {p: f'{base[p]}_fx{i}' + (f'_r{rel[p]}' if i in REL_SPLIT else '') for p in progs}
    patches = {names[p]: fx_patch(PX.get(base[p]) or PF[base[p]], ff2_release_t40(ins, real[p], rel.get(p)),
                                  holds(ram, ins, real[p]))
               for p in progs}
    patches[CUT] = ar.patch(7, 0, *[ar.op(tl=127, rr=15) for _ in range(4)])
    pitch = {p: int(round(PX_OFF[base[p]] if base[p] in PX_OFF else fmfit.sounding_offset(ram, ins[real[p]])))
             for p in progs}
    chans = [{'type': 'fm', 'hw': 7 - k, 'src': v, 'patch': names, 'att': 0} for k, v in enumerate(keep)]
    chans += [{'type': 'fm', 'hw': 7 - len(chans) - k, 'src': v, 'patch': names, 'att': 0}
              for k, v in enumerate(FX_DOUBLE.get(i, ()))]
    arr = types.SimpleNamespace(PATCHES=patches, CHANNELS=chans, PITCH=pitch, INIT=[], VOLUME='follow',
                                PROG_ATT={p: FX_PROG_ATT.get(i, {}).get(real[p], 0) for p in progs})
    song = {'tracks': trs}
    res = ar.build(song, arr, {}, None)
    cut = res['pnames'].index(CUT)
    chs = []
    for t, h, d in res['chans']:         # the cut patch before the stream's end
        assert d[-1] == 0x87
        chs.append((t, h, bytes(d[:-1]) + bytes([0x81, cut, 0x87])))
    res['chans'] = chs
    return dict(ar.song_record(res), voices=keep, progs=sorted(set(real.values())),
                stand_in=sorted({real[p] for p in progs if base[p] not in (f'fx{i}_{real[p]}', f'fit_{real[p]}')}))


def loop_updates(ram, h):
    """Loop period of an effect whose voice loops from its start (driver updates of 256 /
    tempo ticks), or None. Only a loop back to tick 0 is supported (FF2's one looping effect)."""
    trs = oc.tracks_of(bytes(ram), h + 1, 48 * 4 * 16)
    loops = [tr for tr in trs if tr and tr.get('loop_tick') is not None]
    if not loops:
        return None
    if any(tr['loop_tick'] != 0 for tr in loops) or len({tr['end_tick'] for tr in loops}) > 1:
        raise SystemExit('effect loop not from tick 0 or of different periods: not supported')
    tempo = oc.tempo_map(trs)[-1][1]
    return max(1, round(loops[0]['end_tick'] * 256 / tempo))


def main():
    a = sys.argv[1:]
    rom = open(a[0], 'rb').read()
    kit = json.load(open(os.path.join(a[1], 'kit.json')))
    meta = json.load(open(os.path.join(a[1], 'kit_meta.json')))
    base = sd.aram_from_rom(rom)
    out = []
    n_oki = n_fm = 0
    for i in range(128):
        h = cs.be16(base, cs.FF2['song_list'] + 2 * i)
        if h == 0:
            out.append(dict(id=i, kind=None))
            continue
        if not (0x1900 <= h < 0x2900):
            break
        vs = oc.VOICE_SET_OF.get(i, SET_OF_FM.get(i))
        ram = bytearray(base)
        if vs is not None:
            ram = bytearray(sd.voice_set(ram, rom, vs))
        ins = cs.instruments(ram, cs.locate(ram))
        prio = ram[h]
        if (i, None) in oc.FM_SFX or (i, vs) in oc.FM_SFX:
            trs = oc.tracks_of(bytes(ram), h + 1, 48 * 4 * 16)
            rec = fm_effect(bytes(ram), ins, i, trs)
            out.append(dict(id=i, kind='fm', prio=prio, **rec))
            n_fm += 1
            continue
        name = f'sfx_{i:02d}' if f'sfx_{i:02d}' in kit else f'sfx_{i:02d}_v{vs}'
        if name not in kit:
            out.append(dict(id=i, kind=None))
            continue
        secs = meta['phrases'][name]['secs']
        out.append(dict(id=i, kind='oki', prio=prio, phrase=kit[name], name=name,
                        len=int(math.ceil(secs / UPDATE_S)) + 1,
                        att=max(0, oc.phrase_att(meta, name) + OKI_ATT_TRIM.get(i, 0))))
        per = loop_updates(ram, h)
        if per:
            out[-1]['loop'] = per
        n_oki += 1
    while out and out[-1]['kind'] is None:
        out.pop()
    json.dump(out, open(a[2], 'w'))
    si = sorted({p for e in out if e['kind'] == 'fm' for p in e['stand_in']})
    print(f'{len(out)} entries: {n_oki} OKI, {n_fm} FM (stand-in patches for programs {si})')


if __name__ == '__main__':
    main()
