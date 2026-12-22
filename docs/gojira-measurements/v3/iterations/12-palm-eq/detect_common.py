# 12-palm-eq-detect: shared loading, DI event labels and the window metric.
import os
import numpy as np, scipy.signal as sg
from scipy.io import wavfile

SR = 48000
MS = SR // 1000
DI_ROOT = os.environ.get('PALM_DI_ROOT', 'docs/archive')
DEV = ['A01', 'A02', 'A03', 'B02', 'DYN']
HOLD = ['A04', 'A06', 'B01']

def di_path(name):
    if name == 'DYN':
        return DI_ROOT + '/dynamic.wav'
    return DI_ROOT + '/v2/ab-verification/work/in/DI_%s.wav' % name

def load(path):
    rate, x = wavfile.read(path)
    assert rate == SR
    x = x[:, 0] if x.ndim > 1 else x
    if x.dtype == np.int16:
        return x.astype(np.float64) / 32768.0
    return x.astype(np.float64)

def events(name):
    """(peak sample, class) per attack, same rules as common.py of 12-palm-eq."""
    x = load(di_path(name))
    k = 240
    n = len(x) // k
    d = 20 * np.log10(np.sqrt(np.mean(x[:n * k].reshape(n, k) ** 2, axis=1) + 1e-20) + 1e-9)
    out, i, last = [], 4, -100
    while i < len(d) - 120:
        if d[i] > -45 and d[i] - d[i - 4] > 9 and i - last > 20:
            pk = i + int(np.argmax(d[i:i + 8]))
            below = np.nonzero(d[pk + 1:min(pk + 200, len(d))] < d[pk] - 15)[0]
            t15 = (below[0] + 1) * 5 if len(below) else 1000
            out.append((pk * k, 'mute' if t15 < 120 else 'open' if t15 >= 500 else 'mid'))
            last, i = pk, pk + 10
        else:
            i += 1
    return out

def band(x, lo=100, hi=200):
    X = np.fft.rfft(x)
    f = np.fft.rfftfreq(len(x), 1 / SR)
    X[(f < lo) | (f > hi)] = 0
    return np.fft.irfft(X, len(x))

def bell(x, fc=145.0, q=1.0):
    """Unity-gain band-pass of the Palm EQ bell (bilinear, same response as the SVF)."""
    w = 2 * np.pi * fc / SR
    g = np.tan(w / 2)
    k = 1 / q
    a0 = 1 + g * k + g * g
    return sg.lfilter([g * k / a0, 0, -g * k / a0], [1, 2 * (g * g - 1) / a0, (1 - g * k + g * g) / a0], x)

def window(s):
    return slice(s + 20 * MS, s + 120 * MS)

def auc(pos, neg):
    """P(pos > neg) + half ties."""
    if not len(pos) or not len(neg):
        return float('nan')
    neg = np.sort(neg)
    return float(np.mean((np.searchsorted(neg, pos, 'left') + np.searchsorted(neg, pos, 'right')) / 2) / len(neg))
