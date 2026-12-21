#!/usr/bin/env python3
"""00e-boost analysis: linear-time-invariance of Fortin Grind from an impulse, shape vs Boost, held-out DI prediction.

Usage (repo root, numpy): 00e-boost-fr.py <run dir with 48000_*.wav, probe_48000.wav, metrics.csv>
Criteria (fixed in 00e-boost.md before the final run):
  L1 shape: |H|/|H(1 kHz)| of every Boost 5..100 % vs Boost 50 %, 60 Hz..10 kHz, 1/6-oct grid: max dev <= 0.5 dB
  L2 tones: IR-derived gain vs tone gain at -66 dBFS (9 freqs, Boost 50 %): max dev <= 0.3 dB
  L3 held-out DI: residual of conv(DI, IR from impulse) vs the render, relative to render RMS <= -60 dB
"""
import importlib.util
from pathlib import Path
import sys
import csv
import numpy as np

here = Path(__file__).parent
def load(n, f):
    s = importlib.util.spec_from_file_location(n, here/f); m = importlib.util.module_from_spec(s); s.loader.exec_module(m); return m
base = load('capture', '00e-rabea-capture.py'); vin = load('vintage', '00e-vintage.py')
SR = 48000
W = Path(sys.argv[1])
db = lambda v: 20*np.log10(np.maximum(v, 1e-12))

_, x, _, _ = base.read_wav(W/f'probe_{SR}.wav')
_, segs = vin.probe(SR, Path('/tmp/00e-boost-fr-probe.wav'))
imp = int(1.7*SR); PRE = 100; N = int(0.3*SR)

def render(case):
    return base.read_wav(W/f'{SR}_{case}.wav')[1]

def ir(y):
    return y[imp-PRE:imp-PRE+N]/0.5

def tail_db(h):
    return db(np.sqrt(np.mean(h[-2400:]**2))) - db(np.max(abs(h)))

grid = 1000*2**(np.arange(-24, 20)/6.0)   # ~63 Hz .. ~10 kHz, 1/6 octave
grid = grid[(grid >= 60) & (grid <= 10000)]
def mag(h):
    H = np.fft.rfft(h, 1 << 16); f = np.fft.rfftfreq(1 << 16, 1/SR)
    return np.interp(grid, f, abs(H)), np.interp(1000, f, abs(H))

cases = ['boost5', 'boost10', 'boost15', 'boost25', 'center', 'boost75', 'boost100']
names = {'center': 'boost50'}
curves = {}
print('== L1: IR magnitude, shape (re 1 kHz) and gain at 1 kHz ==')
for c in cases:
    y = render(c)
    h = ir(y)
    if np.max(abs(h)) < 1e-9: print(c, 'silent'); continue
    m, m1k = mag(h)
    curves[c] = db(m) - db(m1k)
    print(f'{names.get(c,c):9s} gain@1k={db(m1k):+7.2f} dB  IR tail(last 50 ms) {tail_db(h):7.1f} dB re peak  peak idx {int(np.argmax(abs(h)))-PRE:+d}')
ref = curves['center']
worst = {}
for c, v in curves.items():
    if c == 'center': continue
    worst[c] = float(np.max(abs(v - ref)))
ok1 = all(w <= 0.5 for w in worst.values())
print('L1 shape deviation vs Boost 50 % (max over grid, dB):', {names.get(k, k): round(v, 3) for k, v in worst.items()}, 'PASS' if ok1 else 'FAIL')
print('shape re 1 kHz at Boost 50 % (Hz: dB):', {int(round(f)): round(float(d), 2) for f, d in zip(grid[::2], ref[::2])})

print('\n== L2: IR gain vs tone gain at -66 dBFS (Boost 50 %) ==')
rows = list(csv.DictReader(open(W/'metrics.csv')))
hc = ir(render('center')); worst2 = 0
for f in (50, 60, 100, 180, 400, 1000, 3000, 6000, 10000):
    r = next(r for r in rows if r['sr'] == str(SR) and r['case'] == 'center' and r['segment'] == f'response_{f}')
    Hf = np.fft.rfft(hc, 1 << 18); ff = np.fft.rfftfreq(1 << 18, 1/SR)
    g_ir = db(np.interp(f, ff, abs(Hf)))
    g_t = float(r['fund_gain_db']); worst2 = max(worst2, abs(g_ir - g_t))
    print(f'{f:6d} Hz  tone {g_t:+7.2f}  IR {g_ir:+7.2f}  dev {g_ir-g_t:+.2f}')
ok2 = worst2 <= 0.3
print('L2 max dev', round(worst2, 3), 'dB', 'PASS' if ok2 else 'FAIL')

print('\n== L3: held-out DI + all tone segments predicted by the impulse response ==')
ok3 = True
for c in cases:
    y = render(c); h = ir(y)
    if np.max(abs(h)) < 1e-9: continue
    yhat = np.convolve(x, h)[PRE:PRE+len(x)]
    out = []
    for name, start, n, freqs, level in segs:
        if name in ('di',) or name in ('200_-6', '200_-30', '1k_control', 'imd', 'hf'):
            a, b = y[start+int(.05*SR):start+n], yhat[start+int(.05*SR):start+n]
            rel = db(np.sqrt(np.mean((a-b)**2))) - db(np.sqrt(np.mean(a**2)))
            out.append((name, rel))
            if name == 'di' and rel > -60: ok3 = False
    print(f'{names.get(c,c):9s}', '  '.join(f'{n}:{r:+.1f}' for n, r in out))
print('L3 DI residual <= -60 dB for all Boost points:', 'PASS' if ok3 else 'FAIL')
print('\nOVERALL', 'PASS' if (ok1 and ok2 and ok3) else 'FAIL')
