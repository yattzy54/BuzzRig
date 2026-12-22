#!/usr/bin/env python3
"""06-modern-fit4 · real DI against the live reference (never used by the fit) and the 15 validation knob positions of fit2.
  <venv>/bin/python 06-modern-fit4-di.py <old fuzz_test> <new fuzz_test> <work dir> <DI.wav> ...   (48 kHz DI, local files; needs pedalboard and the AU)
DI: loudest 6 s; output RMS, peak, crest error (core - reference), rms error of the 50 ms level curve over windows above -60 dBFS,
residual = waveform difference / reference after the best polarity, sample lag and gain, dB (lower is closer)."""
import csv, importlib.util, os, subprocess, sys
from pathlib import Path
import numpy as np
HERE = Path(__file__).resolve().parent; SR = 48000
def load(n, f): sp = importlib.util.spec_from_file_location(n, HERE/f); m = importlib.util.module_from_spec(sp); sp.loader.exec_module(m); return m
host = load('host', '06-modern-fit4-host.py'); ref06 = load('ref06', '06-vintage-ref.py'); base = host.base
bins, W, files = sys.argv[1:3], Path(sys.argv[3]), sys.argv[4:]; W.mkdir(parents=True, exist_ok=True)
db = lambda v: 20*np.log10(np.sqrt(np.mean(np.square(v)))+1e-9)
def core(b, x, **k):
    base.write_wav_f32(W/'i.wav', x, x, SR); subprocess.run([b, '--render', W/'i.wav', W/'o.wav', 'mode=1']+[f'{a}={v}' for a, v in k.items()], check=True); y = base.read_wav(W/'o.wav')[1]
    (W/'i.wav').unlink(); (W/'o.wav').unlink(); return y
R = host.Rabea(); tot = {0: [], 1: []}
print('DI              case        old/new: RMS  peak  crest | level curve rms | residual dB')
for f in files:
    sr, x, _, _ = base.read_wav(f); assert sr == SR, f
    n = 6*SR
    if len(x) > n: h = SR//2; e = np.add.reduceat(x**2, np.arange(0, len(x), h)); i = int(np.argmax(np.convolve(e, np.ones(12), 'valid')))*h; x = x[i:i+n]
    for lab, rk, ck in (('center', {}, dict(fuzz=50)), ('fuzz25', dict(p68=.25), dict(fuzz=25)), ('fuzz100', dict(p68=1), dict(fuzz=100))):
        r = R.render(x, **rk); line = []
        for j, b in enumerate(bins):
            y = core(b, x, **ck); m = min(len(r), len(y)); a, c = r[:m], y[:m]; w = m//2400
            A = np.array([db(a[k*2400:k*2400+2400]) for k in range(w)]); C = np.array([db(c[k*2400:k*2400+2400]) for k in range(w)]); q = A > -60
            best = min((1-np.dot(a[8:-8], np.roll(c, l)[8:-8])**2/np.dot(a[8:-8], a[8:-8])/np.dot(c, c)) for l in range(-8, 9))
            v = (db(c)-db(a), 20*np.log10(abs(c).max()/abs(a).max())); s = (v[0], v[1], v[1]-v[0], float(np.sqrt(np.mean((C-A)[q]**2))), 10*np.log10(best)); tot[j].append(s); line.append(s)
        print(f'{Path(f).stem:15s} {lab:8s} ', ' || '.join('%+5.2f %+5.2f %+5.2f | %4.2f | %5.1f' % s for s in line), flush=True)
for j in (0, 1): t = np.abs(np.array(tot[j])); print(('old', 'new')[j], 'mean |error|: RMS %.2f peak %.2f crest %.2f curve %.2f residual -%.1f; max crest %.2f' % (*t.mean(0), t[:, 2].max()))
x, segs = ref06.build(); ref = {}
for r in csv.DictReader(open(HERE/'06-modern-fit2-validate.csv')): ref.setdefault(r['case'], {})[(r['f'], int(r['level']))] = float(r['gain_db'])
lim = {'fuzz': (2.5, 2.5), 'bass': (1.5, 2.0), 'treble': (2.0, 2.5)}; ok = {0: 0, 1: 0}; print('validation knob positions, max |gain error| dB, small / limited, old -> new')
for c, q in ref.items():
    key = next(k for k in lim if c.startswith(k)); p = float(c[len(key):]); kn = {'fuzz': 50, key: p if key == 'fuzz' else (p/100-.5)*24}; res = []
    for j, b in enumerate(bins):
        y = core(b, x, **kn); e = {-84: 0, -12: 0}
        for (a, s, n) in segs:
            if a[0] == 'long' or a[1] not in e: continue
            e[a[1]] = max(e[a[1]], abs(ref06.db(ref06.fit(y[s+4800:s+9600], a[0])[1][0])-a[1]-q[(str(a[0]), a[1])]))
        res.append(e); ok[j] += int(e[-84] <= lim[key][0])+int(e[-12] <= lim[key][1])
    print(f'{c:10s} small {res[0][-84]:.2f} -> {res[1][-84]:.2f} (limit {lim[key][0]})  limited {res[0][-12]:.2f} -> {res[1][-12]:.2f} (limit {lim[key][1]})')
print(f'PASS {ok[0]}/30 -> {ok[1]}/30')
