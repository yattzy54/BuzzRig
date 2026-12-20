import numpy as np
from scipy import signal
from common9 import *
from gtrace import gtrace, split
X = []; Y = []; names = []
for ser, src, evs in [('di', DI, di_events()), ('nat', NAT, nat_events())]:
    x = read_wav(src)[1][0]; g, _ = gtrace(x, thall(src, 50, ser)); gd = 20*np.log10(np.clip(g, 1e-4, None))
    lp, hp = split(x)
    full = x
    def pk(v, a, b): return 20*np.log10(np.max(np.abs(v[a:b]))+1e-9)
    def rm(v, a, b): return 10*np.log10(np.mean(v[a:b]**2)+1e-18)
    for n, s, e in evs:
        if s < 4800: continue
        i = s//48; seg = gd[i:i+min(30, (e-s)//48)]
        sv = min(1, -np.nanmin(seg)/44)
        f = [pk(hp, s-240, s+960), rm(hp, s-1440, s-240), pk(lp, s-240, s+960), rm(lp, s-1440, s-240), pk(full, s-240, s+960), rm(full, s-1440, s-240), rm(hp, s-4800, s-240), rm(full, s-4800, s-240)]
        X.append(f); Y.append(sv); names.append((ser, n, s))
X = np.array(X); Y = np.array(Y)
lab = ['Php', 'Qhp', 'Plp', 'Qlp', 'Pfull', 'Qfull', 'Qhp100', 'Qfull100']
m = Y < 0.97
print('n', len(Y), 'unsaturated', m.sum())
for j, l in enumerate(lab): print(l, 'corr(all)', round(np.corrcoef(X[:, j], Y)[0, 1], 3), 'corr(unsat)', round(np.corrcoef(X[m, j], Y[m])[0, 1], 3))
A = np.c_[X, np.ones(len(Y))]
co, *_ = np.linalg.lstsq(A[m], Y[m], rcond=None); print('lin fit unsat', dict(zip(lab + ['c'], np.round(co, 3))), 'rmse', np.sqrt(np.mean((A[m]@co - Y[m])**2)))
for k in np.argsort(Y)[:25]: print(names[k], round(Y[k], 2), np.round(X[k], 1))
