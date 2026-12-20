"""Synthetic probes for Thall's low-band ducker. Writes inputs/probes.wav + probes.csv,
renders Thall at 100 %, prints G(t) per probe (G from gtrace: y = G*LP2 - HP2, 226 Hz)."""
import csv, sys
import numpy as np
from common9 import *
from gtrace import gtrace

def saw(f, n, nh=60):
    t = np.arange(n) / SR
    return sum(np.sin(2*np.pi*f*k*t) / k for k in range(1, nh+1) if f*k < 20000) * (2/np.pi)

def norm(x, db): return x / np.max(np.abs(x)) * 10**(db/20)

P = []
L = int(1.5*SR)
def add(name, x): P.append((name, x))
t = np.arange(L) / SR
add('sine55_-18_abrupt', norm(np.sin(2*np.pi*55*t), -18))
add('sine55_-6_abrupt', norm(np.sin(2*np.pi*55*t), -6))
add('sine110_-18_abrupt', norm(np.sin(2*np.pi*110*t), -18))
add('sine300_-18_abrupt', norm(np.sin(2*np.pi*300*t), -18))
add('saw55_-18', norm(saw(55, L), -18))
add('saw55_-30', norm(saw(55, L), -30))
add('saw55_-42', norm(saw(55, L), -42))
add('saw82_-18', norm(saw(82.4, L), -18))
add('saw41_-18', norm(saw(41.2, L), -18))
add('saw110_-18', norm(saw(110, L), -18))
add('saw220_-18', norm(saw(220, L), -18))
add('saw55_-18_ramp50ms', norm(saw(55, L), -18) * np.minimum(1, t/0.05))
s55 = norm(np.sin(2*np.pi*55*t), -30)
x = s55.copy(); x[int(.5*SR):int(.5*SR)+int(.3*SR)] += norm(np.sin(2*np.pi*1000*t[:int(.3*SR)]), -18); add('sine55_-30+1k_-18_at500', x)
x = s55.copy(); x[int(.5*SR):int(.5*SR)+int(.3*SR)] += norm(np.sin(2*np.pi*330*t[:int(.3*SR)]), -18); add('sine55_-30+330_-18_at500', x)
x = s55.copy(); x[int(.5*SR)] += 0.25; add('sine55_-30+click_at500', x)
rng = np.random.default_rng(1)
x = s55.copy(); x[int(.5*SR):int(.8*SR)] += norm(rng.standard_normal(int(.3*SR)), -12) ; add('sine55_-30+noise_at500', x)
# Level staircase of a 55 Hz saw: 100 ms steps from -60 to -6 dB, then down.
st = list(range(-60, -5, 3)) + list(range(-9, -61, -3))
x = np.concatenate([norm(saw(55, int(.25*SR)), d) for d in st]); add('saw55_stairs', x)
# Same with sine
x = np.concatenate([norm(np.sin(2*np.pi*55*np.arange(int(.25*SR))/SR), d) for d in st]); add('sine55_stairs', x)

gap = int(0.6*SR); sig = [np.zeros(gap)]; rows = []
for name, x in P:
    a = sum(len(v) for v in sig); sig += [x, np.zeros(gap)]; rows.append((name, a, a+len(x)))
x = np.concatenate(sig)
write_wav(HERE/'inputs/probes.wav', x)
with open(HERE/'inputs/probes.csv', 'w', newline='') as fh:
    w = csv.writer(fh); w.writerow(['probe', 'start', 'end']); w.writerows(rows)
x = read_wav(HERE/'inputs/probes.wav')[1][0]
y = thall(HERE/'inputs/probes.wav', 100, 'probes')
g, e = gtrace(x, y)
T = [0, 1, 2, 3, 5, 10, 20, 50, 100, 200, 300, 500, 700, 1000, 1400]
print('ms', ' '.join(f'{v:5d}' for v in T))
for name, a, b in rows:
    if 'stairs' in name: continue
    print(f'{name:26s}', ' '.join(f'{g[a//48+v]:5.2f}' if a//48+v < b//48 else '   - ' for v in T))
for name, a, b in rows:
    if 'stairs' not in name: continue
    print(name, 'G at the end of each 250 ms step (dB level):')
    print('  ', ' '.join(f'{d}:{g[a//48+(i+1)*250-20]:.2f}' for i, d in enumerate(st)))
