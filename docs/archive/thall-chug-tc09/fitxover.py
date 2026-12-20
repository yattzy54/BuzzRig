"""Fit Thall's crossover: y = G*LP(x) + s*HP(x), LR2 (squared 1st-order) at fc, bilinear.
Grid-search fc on windows where G is constant (released: E2_18 300-1000 ms; cut: E1_18 30-100 ms)."""
import numpy as np
from scipy import signal
from common9 import *

x = thall(NAT, 0, 'nat'); y = thall(NAT, 100, 'nat')
ev = {n: s for n, s, e in nat_events()}

def lr2(fc, order=1):
    b, a = signal.butter(order, fc, 'low', fs=SR); bh, ah = signal.butter(order, fc, 'high', fs=SR)
    return (b, a), (bh, ah)

def parts(fc, order=1):
    (b, a), (bh, ah) = lr2(fc, order)
    lp = signal.lfilter(b, a, signal.lfilter(b, a, x)); hp = signal.lfilter(bh, ah, signal.lfilter(bh, ah, x))
    return lp, hp

def fit(fc, segs, order=1):
    lp, hp = parts(fc, order)
    res = []
    for s0, a, z in segs:
        A, Z = s0 + a * 48, s0 + z * 48
        M = np.stack([lp[A:Z], hp[A:Z]], 1)
        coef, r, *_ = np.linalg.lstsq(M, y[A:Z], rcond=None)
        e = y[A:Z] - M @ coef
        res.append((coef, 10 * np.log10(np.sum(e**2) / np.sum(y[A:Z]**2))))
    return res

for order in (1, 2):
    best = None
    for fc in np.arange(150, 320, 2.0):
        r = fit(fc, [(ev['nat_E2_18'], 400, 1000), (ev['nat_E1_18'], 30, 100), (ev['nat_A1_18'], 30, 100)], order)
        tot = sum(q for _, q in r)
        if best is None or tot < best[0]: best = (tot, fc, r)
    print('order', order, 'fc', best[1], [(np.round(c, 3), round(q, 1)) for c, q in best[2]])
