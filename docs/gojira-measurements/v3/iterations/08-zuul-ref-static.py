#!/usr/bin/env python3
"""08-zuul-ref static analysis: gain per level on the up/down 1 kHz staircase for each Zuul threshold."""
import sys
from pathlib import Path
import numpy as np
SR = 48000
work = Path(sys.argv[1])
LAT = 32  # Pre FX section latency measured in 00e-boost; staircase segments are long, so only used to align windows
up = list(range(-90, -9, 2)); n = len(up); seg = int(0.5 * SR); t0 = int(1.5 * SR)

def rms(v): return np.sqrt(np.mean(v.astype(np.float64) ** 2) + 1e-300)

def gains(p):
    x = np.load(work / 'static_x.npy'); y = np.load(work / f'static_t{p}_y.npy')
    out = {}
    for k, lv in enumerate(up):
        for d, off in (('up', k), ('down', n + (n - 1 - k))):
            a = t0 + off * seg + int(0.3 * SR) + LAT; b = t0 + (off + 1) * seg - 100
            out[(d, lv)] = 20 * np.log10(rms(y[a:b]) / rms(x[a - LAT:b - LAT]))
    return out

def cross(g, d, target):
    """first level (up) / last level (down) where the gain is above `target` dB, linear interpolation between steps."""
    lv = up if d == 'up' else up[::-1]
    prev = None
    for l in lv:
        v = g[(d, l)]
        if prev is not None and ((d == 'up' and prev[1] < target <= v) or (d == 'down' and prev[1] >= target > v)):
            return prev[0] + (l - prev[0]) * (target - prev[1]) / (v - prev[1])
        prev = (l, v)
    return float('nan')

if __name__ == '__main__':
    print('thr%  floor(dB@-90) | up: -40/-20/-3 dB cross | down: -3/-20/-40 dB cross | hysteresis(-3dB) | gain at -10')
    for p in (0, 10, 20, 35, 50, 65, 80, 100):
        g = gains(p)
        fl = g[('up', -90)]
        u3, u20, u40 = cross(g, 'up', -3), cross(g, 'up', -20), cross(g, 'up', -40)
        d3, d20, d40 = cross(g, 'down', -3), cross(g, 'down', -20), cross(g, 'down', -40)
        print(f'{p:4d} {fl:8.1f} | {u40:7.1f} {u20:7.1f} {u3:7.1f} | {d3:7.1f} {d20:7.1f} {d40:7.1f} | {u3 - d3:6.2f} | {g[("up", -10)]:+.2f}')
    if '--table' in sys.argv:
        for p in (35,):
            g = gains(p)
            print('\nlevel  up   down  (threshold', p, '%)')
            for l in up: print(f'{l:5d} {g[("up", l)]:7.2f} {g[("down", l)]:7.2f}')
