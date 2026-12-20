import numpy as np
from scipy import signal
from common9 import *
from gtrace import gtrace
rows = []
for ser, src, evs in [('di', DI, di_events()), ('nat', NAT, nat_events())]:
    x = read_wav(src)[1][0]; g, _ = gtrace(x, thall(src, 50, ser)); gd = 20*np.log10(np.clip(g, 1e-4, None))
    for fd in (226, 800, 2000):
        sos = signal.butter(2, fd, 'high', fs=SR, output='sos'); h = signal.sosfilt(sos, x)
        for n, s, e in evs:
            if s < 1440: continue
            i = s//48; seg = gd[i:i+min(30, (e-s)//48)]
            sv = min(1, -np.nanmin(seg)/44)
            P = 20*np.log10(np.max(np.abs(h[s-240:s+960]))+1e-9)
            Q = 20*np.log10(np.max(np.abs(h[s-1440:s-240]))+1e-9)
            rows.append((ser, fd, n, s, sv, P, Q))
import itertools
for fd in (226, 800, 2000):
    R = np.array([(r[4], r[5], r[6]) for r in rows if r[1] == fd and r[0] == 'di'])
    s, P, Q = R.T
    lin = 20*np.log10(np.maximum(10**(P/20) - 10**(Q/20), 1e-6))
    for name, f in (('P', P), ('P-Q', P - Q), ('lin', lin), ('P-0.5Q', P - .5*Q)):
        print(fd, name, 'corr', round(np.corrcoef(f, s)[0, 1], 3))
fd = 800
for r in rows:
    if r[1] == fd: print(r[0], r[2][:10], r[3], f's={r[4]:.2f} P={r[5]:.1f} Q={r[6]:.1f}')
