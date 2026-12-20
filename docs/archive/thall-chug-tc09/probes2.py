"""Probe set 2: click threshold, hold/release shape, retrigger interval, band of the detector."""
import csv
import numpy as np
from scipy import signal
from common9 import *
from gtrace import gtrace

def norm(x, db): return x / np.max(np.abs(x)) * 10**(db/20)
L = int(1.2*SR); t = np.arange(L)/SR
s55 = norm(np.sin(2*np.pi*55*t), -30)
P = []
for cdb in (-60, -50, -45, -40, -35, -30, -24, -18, -12, -6):
    x = s55.copy(); x[int(.3*SR)] += 10**(cdb/20); P.append((f'click{cdb}', x))
# click on silence-ish carrier at -50
s55q = norm(np.sin(2*np.pi*55*t), -50)
for cdb in (-40, -20):
    x = s55q.copy(); x[int(.3*SR)] += 10**(cdb/20); P.append((f'q50_click{cdb}', x))
# HF-only burst (4 kHz, abrupt) and LF-only amplitude step (no discontinuity)
for name, f in (('burst4k_abrupt', 4000), ('burst4k_ramp20', 4000)):
    x = s55.copy(); n = int(.1*SR); b = norm(np.sin(2*np.pi*f*np.arange(n)/SR), -24)
    if 'ramp' in name: b *= np.minimum(1, np.arange(n)/(.02*SR))
    x[int(.3*SR):int(.3*SR)+n] += b; P.append((name, x))
x = s55 * np.where(t >= .3, 4.0, 1.0); P.append(('lf_step_x4_at_zero_cross', x))  # step at t where sin(0)? (0.3*55=16.5 cycles -> crest)
x = s55 * np.where(t >= 0.3 + 0.5/55*0, 1.0, 1.0); 
# step exactly at zero crossing (t = 17/55)
tz = 17/55; x = s55 * np.where(t >= tz, 4.0, 1.0); P.append(('lf_step_x4_zc', x))
# smooth LF swell -30 -> -12 over 20 ms
x = s55 * np.clip(1 + 7*(t-.3)/.02, 1, 8); P.append(('lf_swell_20ms', x))
# impulse trains at intervals
for ms in (25, 50, 100, 150, 200, 300):
    x = s55.copy(); x[int(.1*SR)::int(ms*48)] += 10**(-24/20); P.append((f'train{ms}ms', x))
# LP-filtered click (only < 200 Hz) vs HP-filtered click (> 1 kHz)
imp = np.zeros(4800); imp[0] = 1
b, a = signal.butter(4, 200, 'low', fs=SR); lpimp = signal.lfilter(b, a, imp)
b, a = signal.butter(4, 1000, 'high', fs=SR); hpimp = signal.lfilter(b, a, imp)
for name, k in (('click_lp200', lpimp), ('click_hp1k', hpimp)):
    x = s55.copy(); x[int(.3*SR):int(.3*SR)+4800] += k/np.max(np.abs(k))*10**(-18/20); P.append((name, x))

gap = int(.6*SR); sig = [np.zeros(gap)]; rows = []
for name, x in P:
    a = sum(len(v) for v in sig); sig += [x, np.zeros(gap)]; rows.append((name, a, a+len(x)))
write_wav(HERE/'inputs/probes2.wav', np.concatenate(sig))
with open(HERE/'inputs/probes2.csv', 'w', newline='') as fh:
    w = csv.writer(fh); w.writerow(['probe', 'start', 'end']); w.writerows(rows)
x = read_wav(HERE/'inputs/probes2.wav')[1][0]
y = thall(HERE/'inputs/probes2.wav', 100, 'probes2')
g, _ = gtrace(x, y)
T = [-5, 0, 1, 2, 3, 5, 10, 20, 40, 60, 80, 100, 120, 140, 160, 180, 200, 250, 300, 400, 600]
print('ms rel 300', ' '.join(f'{v:5d}' for v in T))
for name, a, b in rows:
    if name.startswith('train'): continue
    o = a//48 + 300
    print(f'{name:24s}', ' '.join(f'{g[o+v]:5.2f}' for v in T))
for name, a, b in rows:
    if not name.startswith('train'): continue
    o = a//48 + 100
    print(name, 'G over first 800 ms (every 10 ms):'); print('  ', ' '.join(f'{g[o+v]:.2f}' for v in range(0, 800, 10)))
