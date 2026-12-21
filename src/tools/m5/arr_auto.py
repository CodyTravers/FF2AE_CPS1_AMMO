"""Arrangement A's style for any FF2 song (milestone 5): the rules of tools/m5/arr_stage1_a4.py
applied to a song's own voices, so each song starts from the same palette and only its own
choices (levels, which voice the echo copies) are written per song.

- Every SNES voice with pitched notes gets an FM channel (FF2's songs use at most 8 voices).
  Every pitched program plays its fitted patch (tools/m5/patches_fit.py, so A's
  hand patches 19 lead_brass, 15 lead_saw, 16 pluck, 18 guitar_dist, 28-31 bass_punch are
  unused: HAND_PATCHES), the bass at FF2's octave (BASS_OCT).
- Unpitched notes (13, 21-25, 27) go to the OKI with the kit's own phrase ('auto'), one OKI
  channel per SNES drum voice on 0-2 (the voice with the most kicks and snares on 0); a 4th
  drum voice shares the channel with the fewest hits. OKI 3 stays free for the effects.
- A spare FM channel plays the lead's echo (a 1/16 later, 14 steps quieter, detuned), as A.

make(song, **opts) returns the arrangement as a namespace for tools/m5/arrange.py's build.
opts: lead (SNES voice the echo copies; default the voice with the most lead notes),
      echo (False: none), att ({SNES voice: FM base attenuation, 0.75 dB steps}),
      oki_att ({SNES voice: OKI attenuation, about 3 dB steps}), fm_shift (added to every FM
      channel's attenuation), patch ({prog: patch name}), transpose ({SNES voice: semitones}),
      bass_oct (semitones every bass note (programs 28-31, on any voice) moves: 12 = A's octave
      up, 0 = FF2's octave; default BASS_OCT, so one value switches every song (stage 1 A4
      reads it too) and a song's arr file can override it),
      detune (True: a voice's first FF2 tuning ($0C, 1/256 semitone) above 0 becomes its key
      fraction (1/64 semitone), so FF2's unison doublings keep their chorus; tunings at or
      below 0 play untuned),
      levels ({SNES voice: share of FF2's mix in dB, tools/m5/song_levels.py's SNES column}):
      the FM channel numbers are given by importance, so the channels the FM effects take
      (7, then 6) are the free ones, then the echo, then the quietest parts; the driver
      restores a part's patch at its first key-on after the effect,
      master (dB, + louder): the song's master level, so the songs keep FF2's song-to-song
      loudness (tools/m5/song_loudness.py, anchored to stage 1).
      tools/m5/song_levels.py measures each voice's share against FF2's for these.
"""
import os
import sys
import types

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arrange as ar  # noqa: E402
from patches import P  # noqa: E402
from patches_fit import P as PF  # noqa: E402
from prog_att import PROG_ATT  # noqa: E402

UNPITCHED = (13, 21, 22, 23, 24, 25, 27)
# every lead, guitar and bass on its fitted patch (tools/m5/patches_fit.py);
# A's hand patches below stay unused (HAND_PATCHES = True brings them back)
HAND_PATCHES = False
HAND = {19: 'lead_brass', 15: 'lead_saw', 16: 'pluck', 18: 'guitar_dist',
        28: 'bass_punch', 29: 'bass_punch', 30: 'bass_punch', 31: 'bass_punch'}
BASS = (28, 29, 30, 31)
LEADS = (19, 15)
# A's base attenuation per role (arr_stage1_a: bass 3, lead 0, guitar 6-8); fitted patches 6
ROLE_ATT = {'bass': 3, 'lead': 0, 'guitar': 6, 'pluck': 2, 'other': 6}
# sounding octave over the driver key (tools/m5/pitch.py): 19 sounds an octave up; program 9's
# patch is fitted at its loop rate (+0) and makes the loop's 10th harmonic itself (carrier MUL 10)
PITCH = {9: 0, 19: 12, 24: 12}
# A's LFO: triangle at about 6.5 Hz (the hand leads use PMS 2-3)
INIT = [(0x18, 0xCD), (0x19, 0x80 | 0x0C), (0x19, 0x00), (0x1B, 0x02)]
HAT_ATT = 1
# bass octave: A played the bass an octave over FF2's (12); now FF2's octave (0)
BASS_OCT = 0


def role(progs):
    if progs and all(p in BASS for p in progs):
        return 'bass'
    if any(p in LEADS for p in progs):
        return 'lead'
    if 18 in progs:
        return 'guitar'
    if progs == {16}:
        return 'pluck'
    return 'other'


def make(song, lead=None, echo=True, att=None, patch=None, transpose=None, oki_att=None, fm_shift=0,
         bass_oct=None, detune=False, levels=None, master=0.0, cymbal_wins=None):
    bass_oct = BASS_OCT if bass_oct is None else bass_oct
    # master level (dB): every FM channel in 0.75 dB steps, every OKI channel in 3 dB steps;
    # a part already at attenuation 0 cannot go louder (tools/m5/song_loudness.py shows the rest)
    fm_shift -= round(master / 0.75)
    oki_master = -round(master / 3.0)
    att, patch, transpose, oki_att = att or {}, patch or {}, transpose or {}, oki_att or {}
    pitched, drums = {}, {}
    _, end_t = ar.song_span(song)
    for v, tr in enumerate(song['tracks']):
        if not tr or not tr['events']:
            continue
        ns = ar.notes_of(tr, {}, horizon=end_t)
        pp = {n['prog'] for n in ns if n['prog'] not in UNPITCHED and n['prog'] is not None}
        if pp:
            pitched[v] = (pp, sum(1 for n in ns if n['prog'] in pp))
        dn = [n for n in ns if n['prog'] in UNPITCHED]
        if dn:
            drums[v] = (sum(1 for n in dn if n['prog'] in (21, 22)), len(dn))
    names = {}
    for v, (pp, _) in pitched.items():
        for p in pp:
            names[p] = patch.get(p, HAND.get(p, f'fit_{p}') if HAND_PATCHES else f'fit_{p}')
    patches = {n: (P[n] if n in P else PF[n]) for n in sorted(set(names.values()))}
    chans = []
    hw = 0
    for v in sorted(pitched):
        pp, _ = pitched[v]
        r = role(pp)
        spec = {'type': 'fm', 'hw': hw, 'src': v, 'patch': {p: names[p] for p in pp},
                'att': att.get(v, ROLE_ATT[r]) + fm_shift, 'transpose': transpose.get(v, 0)}
        if v in drums:
            spec['keep'] = lambda n: n['prog'] not in UNPITCHED
        if detune:
            tune = next((e['v'] for e in song['tracks'][v]['events'] if e['k'] == 'tune'), 0)
            if round(tune / 4) > 0:
                spec['kf'] = min(63, round(tune / 4))
        chans.append(spec)
        hw += 1
    if echo and hw < 8 and pitched:
        if lead is None:
            cand = [(n, v) for v, (pp, n) in pitched.items() if role(pp) == 'lead']
            lead = max(cand)[1] if cand else max((n, v) for v, (pp, n) in pitched.items())[1]
        base = next(c for c in chans if c['src'] == lead)
        chans.append(dict(base, hw=hw, att=base['att'] + 14, delay=12, kf=10, echo=True))
        hw += 1
    if levels:
        # FM effects take FM 7, then 6 (tools/m5/z80/driver.c): free channels go there first,
        # then the echo, then the parts with the lowest share of FF2's mix
        rank = sorted(range(len(chans)), key=lambda i: (not chans[i].get('echo'),
                                                        levels.get(chans[i]['src'], 0.0)))
        top = 7 - (8 - len(chans))
        for k, i in enumerate(rank):
            chans[i]['hw'] = top - k
    order = sorted(drums, key=lambda v: (-drums[v][0], -drums[v][1], v))
    groups = [[v] for v in order[:3]]
    for v in order[3:]:
        min(groups, key=lambda g: sum(drums[u][1] for u in g)).append(v)

    def dmap(extra, own=None):
        def f(n):
            if n['prog'] not in UNPITCHED:
                return None
            e = extra if own is None else own.get(n['src'], 0) + oki_master
            return ('auto', (HAT_ATT if n['prog'] == 24 else 0) + e)
        return f
    for k, g in enumerate(groups):
        # with cymbal_wins each voice on a shared channel keeps its own attenuation (else the
        # channel takes its loudest voice's setting for every voice)
        own = oki_att if cymbal_wins and len(g) > 1 else None
        chans.append({'type': 'oki', 'hw': k, 'src': g,
                      'map': dmap(max(oki_att.get(v, 0) for v in g) + oki_master, own)})
        if cymbal_wins and len(g) > 1:
            chans[-1]['cymbal_wins'] = cymbal_wins
    pitch = dict(PITCH)
    pitch.update({p: bass_oct for p in BASS})
    return types.SimpleNamespace(PATCHES=patches, CHANNELS=chans, PITCH=pitch, INIT=INIT,
                                 VOLUME='follow', lead=lead,
                                 PROG_ATT={} if HAND_PATCHES else PROG_ATT)
