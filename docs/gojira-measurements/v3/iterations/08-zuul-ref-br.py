#!/usr/bin/env python3
"""08-zuul-ref: the same Zuul probes through BuzzRig (Legacy NoiseGate / Studio KeyGate), amp+cab off.
Usage: uv run --with numpy python3 08-zuul-ref-br.py RENDER_BIN ZREF_DIR OUT_DIR
Inputs are the exact wav files that were fed to Zuul (static_t0_in.wav, timing_t*_in.wav)."""
import sys, subprocess, importlib.util
from pathlib import Path
import numpy as np
RENDER, ZREF, OUT = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3]); OUT.mkdir(parents=True, exist_ok=True)
HERE = Path(__file__).parent
s = importlib.util.spec_from_file_location('c', HERE / '00e-rabea-capture.py'); c = importlib.util.module_from_spec(s); s.loader.exec_module(c)
SR = 48000; LAT = 58
up = list(range(-90, -9, 2)); n = len(up); seg = int(.5 * SR); t0 = int(1.5 * SR)

def render(inp, name, sets):
    out = OUT / f'{name}.wav'
    cmd = [RENDER, '--in', str(inp), '--out', str(out), '--all-off'] + [a for k, v in sets.items() for a in ('--set', f'{k}={v}')]
    subprocess.run(cmd, check=True, capture_output=True)
    return c.read_wav(str(out))[1].astype(np.float64)

def rms(v): return np.sqrt(np.mean(v ** 2) + 1e-300)

def static_gains(x, y):
    g = {}
    for k, lv in enumerate(up):
        for d, off in (('up', k), ('down', n + (n - 1 - k))):
            a = t0 + off * seg + int(.3 * SR); b = t0 + (off + 1) * seg - 100
            g[(d, lv)] = 20 * np.log10(rms(y[a + LAT:b + LAT]) / rms(x[a:b]))
    return g

def cross(g, d, target):
    lv = up if d == 'up' else up[::-1]; prev = None
    for l in lv:
        v = g[(d, l)]
        if prev is not None and ((d == 'up' and prev[1] < target <= v) or (d == 'down' and prev[1] >= target > v)): return prev[0] + (l - prev[0]) * (target - prev[1]) / (v - prev[1])
        prev = (l, v)
    return float('nan')

CONFIGS = {
    'legacy': lambda T: {'gateThresh': T},
    'studio': lambda T: {'kgOn': 1, 'kgThresh': T},
}
if __name__ == '__main__':
    x = np.load(ZREF / 'static_x.npy')
    inp = ZREF / 'static_t0_in.wav'
    print('config thr_dB | floor@-90 | up -3dB cross | down -3dB cross | hyst | gain@-10')
    for cfg, mk in CONFIGS.items():
        for T in (-70, -60, -50, -40):
            y = render(inp, f'static_{cfg}_{T}', mk(T)); g = static_gains(x, y)
            u3, d3 = cross(g, 'up', -3), cross(g, 'down', -3)
            print(f'{cfg:7s} {T:4d} | {g[("up", -90)]:7.1f} | {u3:7.1f} | {d3:7.1f} | {u3 - d3:5.2f} | {g[("up", -10)]:+.2f}')
