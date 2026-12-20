"""G(t) of Thall's low band: y = G*LP2(x) - HP2(x), LR2 226 Hz. LS over 1 ms windows."""
import numpy as np
from scipy import signal
FC = 226.0
from common9 import SR

def split(x, fc=FC):
    b, a = signal.butter(1, fc, 'low', fs=SR); bh, ah = signal.butter(1, fc, 'high', fs=SR)
    return signal.lfilter(b, a, signal.lfilter(b, a, x)), signal.lfilter(bh, ah, signal.lfilter(bh, ah, x))

def gtrace(x, y, hop=48, win=96):
    lp, hp = split(x); r = y + hp
    n = (len(x) - win) // hop
    g = np.full(n, np.nan); e = np.zeros(n)
    for i in range(n):
        a = i * hop; l = lp[a:a + win]; p = np.dot(l, l)
        e[i] = p / win
        if p > 1e-12 * win: g[i] = np.dot(l, r[a:a + win]) / p
    return g, e  # per 1 ms
