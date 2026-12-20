"""Effective Thall/BuzzRig transfer (100 % vs 0 %) at note harmonics, per time window.
Thall at 0 % is bit-transparent, so H = <y100 x*>/<x x*> at each harmonic is the
time-varying filter seen by the note."""
import sys, numpy as np
from common9 import *
R = sys.argv[1]
W = [(5, 25), (25, 100), (100, 300), (300, 1000)]
o = {('thall', c): thall(NAT, c, 'nat') for c in (0, 100)}
o.update({('buzz', c): buzz(R, NAT, c, 'nat_base') for c in (0, 100)})
import csv
f0s = {r['slot']: float(r['f0_hz']) for r in csv.DictReader(open(GM / 'thall-chug-tc05/inputs/natural_slots.csv'))}
for n, s, e in nat_events():
    f0 = f0s[n]
    for a, z in W:
        A, Z = s + a * 48, s + z * 48
        t = np.arange(A, Z); w = np.hanning(Z - A)
        out = []
        for eng in ('thall', 'buzz'):
            hs = []
            for k in (1, 2, 3, 4, 6, 8):
                f = f0 * k
                ph = w * np.exp(-2j * np.pi * f * t / SR)
                X = np.sum(o[(eng, 0)][A:Z] * ph); Y = np.sum(o[(eng, 100)][A:Z] * ph)
                H = Y / X
                hs.append(f'{f:5.0f}:{20*np.log10(abs(H)):6.1f}/{np.degrees(np.angle(H)):4.0f}')
            out.append(eng + ' ' + ' '.join(hs))
        print(f'{n:10s} {a:4d}-{z:<4d} ' + '\n                     '.join(out))
