"""YM2151 voices for the milestone 5 arrangements (own designs).

Operators are given in register order M1, M2, C1, C2. Connections used:
  CON 4: M1 -> C1 and M2 -> C2, two carriers (C1, C2): two 2-op voices, one may be detuned.
  CON 5: M1 -> C1, M2, C2: three carriers sharing one modulator (organ/brass body).
  CON 0: M1 -> C1 -> M2 -> C2, one carrier (bright, gritty basses and hits).
  CON 7: four sine carriers (soft pads, whistles).
Carrier TL is 0 here: the arrangement sets each channel's level with an attenuation.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from arrange import op, patch  # noqa: E402

P = {}

# ---- basses ----
# Punchy picked bass: a bright modulator that decays in ~0.1 s over a sustaining body,
# plus an octave-up pair for definition on small speakers.
P['bass_punch'] = patch(4, 6,
                        op(ar=31, d1r=12, d1l=4, d2r=6, rr=9, tl=27, mul=1, ks=1),
                        op(ar=31, d1r=16, d1l=6, d2r=8, rr=9, tl=36, mul=2, dt1=3, ks=1),
                        op(ar=31, d1r=5, d1l=2, d2r=3, rr=9, tl=0, mul=1, ks=1),
                        op(ar=31, d1r=7, d1l=3, d2r=4, rr=9, tl=12, mul=1, dt1=7, ks=1))
# Rounder bass: lower modulation, slower decay (variant B).
P['bass_warm'] = patch(4, 3,
                       op(ar=31, d1r=8, d1l=3, d2r=3, rr=8, tl=34, mul=1, ks=1),
                       op(ar=31, d1r=10, d1l=5, d2r=4, rr=8, tl=44, mul=1, dt1=3, ks=1),
                       op(ar=31, d1r=3, d1l=1, d2r=2, rr=8, tl=0, mul=1, ks=1),
                       op(ar=31, d1r=4, d1l=2, d2r=2, rr=8, tl=8, mul=1, dt1=7, ks=1))

# ---- leads ----
# Bright brass lead: modulators swell slightly slower than the carriers (brass bloom),
# two detuned pairs for width, vibrato from the LFO (PMS 3).
P['lead_brass'] = patch(4, 5,
                        op(ar=24, d1r=6, d1l=2, d2r=2, rr=7, tl=24, mul=1, ks=1),
                        op(ar=22, d1r=6, d1l=2, d2r=2, rr=7, tl=28, mul=1, dt1=3, ks=1),
                        op(ar=28, d1r=3, d1l=1, d2r=1, rr=7, tl=0, mul=1, ks=1),
                        op(ar=28, d1r=3, d1l=1, d2r=1, rr=7, tl=2, mul=1, dt1=7, ks=1),
                        pms=3)
# Saw-like lead for fast lines: high feedback on M1, sharp attack.
P['lead_saw'] = patch(4, 6,
                      op(ar=31, d1r=4, d1l=2, d2r=2, rr=8, tl=22, mul=1),
                      op(ar=31, d1r=5, d1l=2, d2r=2, rr=8, tl=34, mul=1, dt1=3),
                      op(ar=31, d1r=2, d1l=1, d2r=1, rr=8, tl=0, mul=1),
                      op(ar=31, d1r=3, d1l=1, d2r=1, rr=8, tl=6, mul=1, dt1=7),
                      pms=2)
# Mellow lead (variant B): softer index, rounder attack.
P['lead_soft'] = patch(4, 3,
                       op(ar=22, d1r=4, d1l=2, d2r=1, rr=6, tl=32, mul=1, ks=1),
                       op(ar=20, d1r=4, d1l=2, d2r=1, rr=6, tl=38, mul=2, dt1=3, ks=1),
                       op(ar=24, d1r=2, d1l=1, d2r=1, rr=6, tl=0, mul=1, ks=1),
                       op(ar=24, d1r=2, d1l=1, d2r=1, rr=6, tl=4, mul=1, dt1=7, ks=1),
                       pms=3)

# ---- chords / pads ----
# Brass section stab for chords: one modulator over three carriers (CON 5).
P['brass_sect'] = patch(5, 4,
                        op(ar=22, d1r=5, d1l=3, d2r=2, rr=7, tl=30, mul=1),
                        op(ar=26, d1r=3, d1l=1, d2r=1, rr=7, tl=4, mul=1, dt1=3),
                        op(ar=26, d1r=3, d1l=1, d2r=1, rr=7, tl=0, mul=1),
                        op(ar=26, d1r=3, d1l=1, d2r=1, rr=7, tl=8, mul=2, dt1=7),
                        pms=2)
# String pad: slow attack, detuned carriers, gentle release (variant B and backing lines).
P['strings'] = patch(5, 3,
                     op(ar=16, d1r=2, d1l=1, d2r=0, rr=5, tl=36, mul=1),
                     op(ar=15, d1r=1, d1l=1, d2r=0, rr=5, tl=2, mul=1, dt1=2),
                     op(ar=15, d1r=1, d1l=1, d2r=0, rr=5, tl=0, mul=1, dt1=6),
                     op(ar=15, d1r=1, d1l=1, d2r=0, rr=5, tl=6, mul=2),
                     pms=2)
# Electric piano / clav for comping: bell-ish attack, quick decay.
P['epiano'] = patch(4, 2,
                    op(ar=31, d1r=10, d1l=6, d2r=5, rr=8, tl=34, mul=7, ks=2),
                    op(ar=31, d1r=6, d1l=4, d2r=3, rr=8, tl=30, mul=1, ks=1),
                    op(ar=31, d1r=6, d1l=3, d2r=3, rr=8, tl=0, mul=1, ks=1),
                    op(ar=31, d1r=4, d1l=2, d2r=2, rr=8, tl=4, mul=1, dt1=7, ks=1))
# Plucky synth for arpeggios / ostinatos.
P['pluck'] = patch(4, 5,
                   op(ar=31, d1r=14, d1l=6, d2r=8, rr=10, tl=26, mul=2),
                   op(ar=31, d1r=14, d1l=6, d2r=8, rr=10, tl=32, mul=1, dt1=3),
                   op(ar=31, d1r=8, d1l=4, d2r=6, rr=10, tl=0, mul=1),
                   op(ar=31, d1r=8, d1l=4, d2r=6, rr=10, tl=4, mul=1, dt1=7))

# ---- FM percussion (for parts the OKI kit does not cover) ----
P['fm_tom'] = patch(0, 0,
                    op(ar=31, d1r=31, d1l=15, rr=15, tl=127, mul=1),
                    op(ar=31, d1r=16, d1l=8, d2r=10, rr=10, tl=40, mul=1),
                    op(ar=31, d1r=31, d1l=15, rr=15, tl=127, mul=1),
                    op(ar=31, d1r=9, d1l=6, d2r=8, rr=9, tl=0, mul=1))

# ---- guitars (power-chord parts are played one note per channel) ----
# Overdriven guitar: serial chain with full feedback, every stage bright, slow sustain decay.
P['guitar_dist'] = patch(0, 7,
                         op(ar=31, d1r=3, d1l=2, d2r=1, rr=8, tl=26, mul=1),
                         op(ar=31, d1r=4, d1l=2, d2r=2, rr=8, tl=30, mul=1, dt1=3),
                         op(ar=31, d1r=3, d1l=2, d2r=1, rr=8, tl=38, mul=2),
                         op(ar=31, d1r=2, d1l=1, d2r=2, rr=8, tl=0, mul=1))
# Crunch guitar (variant B): less index, a round body under the edge.
P['guitar_crunch'] = patch(4, 6,
                           op(ar=31, d1r=4, d1l=2, d2r=2, rr=8, tl=28, mul=1),
                           op(ar=31, d1r=6, d1l=3, d2r=3, rr=8, tl=40, mul=3, dt1=3),
                           op(ar=31, d1r=2, d1l=1, d2r=2, rr=8, tl=0, mul=1),
                           op(ar=31, d1r=3, d1l=2, d2r=2, rr=8, tl=10, mul=1, dt1=7))
