#!/usr/bin/env python3
"""08-zuul-ref: -3 dB opening level (dBFS peak) vs tone frequency -> detector HPF behaviour.
Usage: uv run --with numpy python3 08-zuul-ref-freq.py ZREF_DIR RENDER_BIN OUT_DIR
Up staircase -80..-20 dBFS, 0.3 s per step, after 1.0 s silence (inputs: freq_{f}_t{p}_in.wav = what Zuul got)."""
import sys, subprocess, importlib.util
from pathlib import Path
import numpy as np
ZREF, RENDER, OUT = Path(sys.argv[1]), sys.argv[2], Path(sys.argv[3]); OUT.mkdir(parents=True, exist_ok=True)
HERE = Path(__file__).parent
s = importlib.util.spec_from_file_location('c', HERE / '00e-rabea-capture.py'); c = importlib.util.module_from_spec(s); s.loader.exec_module(c)
SR = 48000; lv = list(range(-80, -19, 2)); seg = int(.3 * SR); t0 = SR
FREQS = (55, 120, 400, 1000, 4000)
def rms(v): return np.sqrt(np.mean(v.astype(np.float64) ** 2) + 1e-300)
def open_level(x, y, lat, target=-3.0):
    g = []
    for k in range(len(lv)):
        a = t0 + k * seg + int(.15 * SR); b = t0 + (k + 1) * seg - 100
        g.append(20 * np.log10(rms(y[a + lat:b + lat]) / rms(x[a:b])))
    for k in range(1, len(lv)):
        if g[k - 1] < target <= g[k]: return lv[k - 1] + 2 * (target - g[k - 1]) / (g[k] - g[k - 1])
    return float('nan')
def run(cfg, p, sets):
    row = []
    for f in FREQS:
        x = np.load(ZREF / f'freq_{f}_x.npy'); out = OUT / f'fq_{cfg}_{f}.wav'
        subprocess.run([RENDER, '--in', str(ZREF / f'freq_{f}_t{p}_in.wav'), '--out', str(out), '--all-off'] + [a for k, v in sets.items() for a in ('--set', f'{k}={v}')], check=True, capture_output=True)
        row.append(open_level(x, c.read_wav(str(out))[1], 58))
    return row
if __name__ == '__main__':
    print('open level (-3 dB), dBFS peak:          ' + ' '.join(f'{f:7d}Hz' for f in FREQS))
    for p in (35, 65):
        row = [open_level(np.load(ZREF / f'freq_{f}_x.npy'), np.load(ZREF / f'freq_{f}_t{p}_y.npy'), 32) for f in FREQS]
        print(f'Zuul {p}%                               ' + ' '.join(f'{v:9.1f}' for v in row))
    for tag, p, sets in (('Legacy thr-59.5 (~Z35)', 35, {'gateThresh': -59.5}), ('Legacy thr-42.6 (~Z65)', 65, {'gateThresh': -42.6}),
                         ('Studio thr-52.4 hpf120 (~Z35)', 35, {'kgOn': 1, 'kgThresh': -52.4}), ('Studio thr-41.5 hpf120 (~Z65)', 65, {'kgOn': 1, 'kgThresh': -41.5})):
        print(f'{tag:38s}' + ' '.join(f'{v:9.1f}' for v in run(tag.split()[0] + tag[-4:], p, sets)))
