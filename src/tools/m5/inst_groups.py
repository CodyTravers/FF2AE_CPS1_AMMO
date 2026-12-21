#!/usr/bin/env python3
"""Step 4 contact clips for the pitched groups: for each program of a group, FF2's instrument
alone (the S-DSP render tools/m5/fmfit.py made: three notes), then arrangement A's hand patch
for that program where A has one (rendered as A plays it: the basses an octave up), then the
fitted YM2151 patch (ymfm, same notes), level-matched by tools/m5/contact.py.

usage: inst_groups.py <fmfit dir> <out dir> [group...]   (groups: bass leads guitars pads)
"""
import json
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

GROUPS = {
    'bass': [28, 29, 30, 31],
    'leads': [15, 19, 16, 9],
    'guitars': [18, 17],
    'pads': [20, 26, 12, 32, 34, 10, 14],
}
# roles known from the stage 1 decode (docs/m5_sound.md, voice roles); others by number only
NAMES = {28: 'bass', 19: 'lead (sounds an octave up)', 15: 'lead', 16: 'arpeggio',
         18: 'power-chord guitar', 20: 'melody / pad'}


# arrangement A's patch per program (docs/m5_sound.md recipe: basses 28-31 bass_punch an
# octave up, 18 guitar_dist, 15 lead_saw, 19 lead_brass, 16 pluck)
A_PATCH = {28: ('bass_punch', 12), 29: ('bass_punch', 12), 30: ('bass_punch', 12),
           31: ('bass_punch', 12), 18: ('guitar_dist', 0), 15: ('lead_saw', 0),
           19: ('lead_brass', 0), 16: ('pluck', 0)}


def render_a(rec, name, transpose, path):
    import fmfit
    import snes_dsp as sd
    from patches import P
    hp = P[name]
    pd = dict(con=hp['con'], fb=hp['fb'], ops=[{k: o[k] for k in fmfit.OPKEYS} for o in hp['ops']])
    notes = [dict(n, midi=n['midi'] + transpose) for n in rec['notes']]
    fmfit.wav(path, fmfit.render_fm([pd], notes)[0], fmfit.YSR)


def main():
    a = sys.argv[1:]
    fit, out = a[0], a[1]
    groups = a[2:] or list(GROUPS)
    os.makedirs(out, exist_ok=True)
    here = os.path.dirname(os.path.abspath(__file__))
    for g in groups:
        pairs = []
        for p in GROUPS[g]:
            j = os.path.join(fit, f'{p}.json')
            if not os.path.exists(j):
                continue
            rec = json.load(open(j))
            keys = ', '.join(str(n['key']) for n in rec['notes'])
            vers = [['FF2 (S-DSP model)', os.path.join(fit, f'{p}_snes.wav')]]
            if p in A_PATCH:
                aw = os.path.join(out, f'{p}_A.wav')
                render_a(rec, *A_PATCH[p], aw)
                vers.append([f'A ({A_PATCH[p][0]})', aw])
            vers.append(['fitted (CPS-1)', os.path.join(fit, f'{p}_fm.wav')])
            pairs.append(dict(label=f"program {p} {NAMES.get(p, '')}, keys {keys}", versions=vers))
        pj = os.path.join(out, f'{g}_pairs.json')
        json.dump(pairs, open(pj, 'w'), indent=1)
        subprocess.run([sys.executable, '-I', os.path.join(here, 'contact.py'), pj,
                        os.path.join(out, f'm5_inst_{g}')], check=True)


if __name__ == '__main__':
    main()
