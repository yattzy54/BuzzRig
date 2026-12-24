#!/usr/bin/env python3
"""18-tracker-latency: how far the label times are from the attack seen in the audio.

Usage: 18-tracker-latency_labels.py LABELS.tsv README.md EXCERPT [EXCERPT...]
README.md lists the sources ("1. `path` ..."); excerpts are 1-based. Prints no file names.
Two independent estimates of the attack within +-40 ms of a label:
  env  - high band (>1.5 kHz) RMS, 1 ms: the 25 % point of the steepest rise
  flux - spectral flux, 5 ms window, 1 ms step: the start of the strongest peak
"""
import csv, re, sys
import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, sosfiltfilt

labels, readme, want = sys.argv[1], sys.argv[2], [int(v) for v in sys.argv[3:]]
paths = re.findall(r'^\d+\. `([^`]+)`', open(readme).read(), re.M)
rows = list(csv.DictReader(open(labels), delimiter='\t'))
allenv, allflux, agree = [], [], []

def start_of(curve, k):
    lo = curve[max(0, k - 12):k + 1].min()
    level = lo + 0.25 * (curve[k] - lo)
    i = k
    while i > 0 and curve[i - 1] > level:
        i -= 1
    return i

for n in want:
    name = paths[n - 1].split('/')[-1]
    sr, x = wavfile.read(paths[n - 1], mmap=False)
    full = np.iinfo(x.dtype).max if x.dtype.kind == 'i' else 1.0
    x = (x if x.ndim == 1 else x[:, 0]).astype(float) / full
    sos = butter(4, 1500, 'high', fs=sr, output='sos')
    for typ in ('new', 'repeat', 'legato'):
        env, flux = [], []
        for r in rows:
            if r['source'] != name or r['type'] != typ:
                continue
            t = float(r['start_s'])
            a = int((t - 0.2) * sr)
            y = x[a:a + int(0.4 * sr)]
            ms = sr / 1000.0
            h = sosfiltfilt(sos, y)
            e = np.array([np.sqrt(np.mean(h[int(i * ms):int((i + 1) * ms)] ** 2)) for i in range(399)])
            w = int(5 * ms)
            s = np.array([np.abs(np.fft.rfft(np.diff(y[int(i * ms):int(i * ms) + w]) * np.hanning(w - 1))) for i in range(394)])
            f = np.r_[0, np.maximum(s[1:] - s[:-1], 0).sum(1)]
            f = np.convolve(f, np.ones(3) / 3, 'same')
            rise = np.r_[np.zeros(3), e[3:] - e[:-3]]
            k = 160 + int(np.argmax(rise[160:240]))
            top = k + int(np.argmax(e[k:k + 4]))
            env.append(start_of(e, top) - 200)
            # flux window [i, i+5) ms: energy enters at its end
            kf = 157 + int(np.argmax(f[157:237]))
            flux.append(start_of(f, kf) + 4 - 200)
        if env:
            env, flux = np.array(env, float), np.array(flux, float)
            q = lambda v: ' '.join(f'{p:+6.1f}' for p in np.percentile(v, [5, 25, 50, 75, 95]))
            print(f'excerpt {n} {typ:7s} n={len(env):3d}  env-label p5/25/50/75/95 {q(env)}  flux-label {q(flux)}')
            if typ != 'legato':
                allenv += list(env); allflux += list(flux); agree += list(env - flux)
allenv, allflux, agree = map(np.array, (allenv, allflux, agree))
for nm, v in (('env-label', allenv), ('flux-label', allflux), ('env-flux', agree)):
    print(f'picks {nm:10s} n={len(v)} median {np.median(v):+.1f} ms, p5..p95 {np.percentile(v,5):+.1f}..{np.percentile(v,95):+.1f}, within 10 ms {100*np.mean(abs(v)<=10):.0f} %')
