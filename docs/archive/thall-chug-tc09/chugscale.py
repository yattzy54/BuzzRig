"""How Thall's structure scales with Chug: fit y = a*x + g*LP2 + h*HP2 on natural notes (rich spectra)."""
import numpy as np
from common9 import *
from gtrace import split
x = read_wav(NAT)[1][0]; lp, hp = split(x)
ev = {n: s for n, s, e in nat_events()}
for c in (5, 10, 25, 50, 75, 90, 100):
    y = thall(NAT, c, 'nat')
    for n in ('nat_E2_18', 'nat_A1_18', 'nat_E1_30'):
        out = []
        for ms in (5, 30, 80, 150, 250, 500, 1200):
            A = ev[n] + ms * 48; Z = A + 480
            M = np.stack([x[A:Z], lp[A:Z], hp[A:Z]], 1)
            co, *_ = np.linalg.lstsq(M, y[A:Z], rcond=None)
            r = 10*np.log10(np.sum((y[A:Z]-M@co)**2)/np.sum(y[A:Z]**2))
            out.append(f'{ms}:[{co[0]:.2f} {co[1]:.2f} {co[2]:.2f}|{r:.0f}]')
        print(f'c{c:3d} {n:10s}', ' '.join(out))
