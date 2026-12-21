#!/usr/bin/env python3
"""08-zuul-ref timing analysis: gain envelope g(t)=y/x (dB) around loud bursts embedded in a quiet 1 kHz tone."""
import sys
from pathlib import Path
import numpy as np
SR = 48000; LAT = 32
work = Path(sys.argv[1])

def envelope(x, y):
    """sample-wise gain where |x| is near its local peak (1 kHz -> ±1 ms window); NaN elsewhere, then interpolated."""
    ax = np.abs(x)
    win = 48
    loc = np.maximum.reduceat(ax, np.arange(0, len(ax), win))
    locmax = np.repeat(loc, win)[:len(ax)]
    ok = ax > 0.85 * locmax
    ok &= locmax > 0
    yy = np.zeros_like(y); yy[:-LAT] = y[LAT:]            # undo the section latency
    g = np.full(len(x), np.nan)
    g[ok] = np.abs(yy[ok]) / ax[ok]
    idx = np.where(ok)[0]
    return np.interp(np.arange(len(x)), idx, g[idx])

def db(v): return 20 * np.log10(np.maximum(v, 1e-9))

def t_cross(g_db, i0, i1, lo, hi, falling):
    """time (ms) between the first points where the curve passes lo and hi dB inside [i0,i1)."""
    seg = g_db[i0:i1]
    if falling: a = np.argmax(seg <= hi); b = np.argmax(seg <= lo)
    else:       a = np.argmax(seg >= lo); b = np.argmax(seg >= hi)
    return (b - a) / SR * 1000

if __name__ == '__main__':
    for p in (20, 35, 65, 100):
        x = np.load(work / f'timing_t{p}_x.npy'); y = np.load(work / f'timing_t{p}_y.npy')
        g = db(envelope(x, y))
        starts = [1.5]; 
        for b in (0.005, 0.02): starts.append(starts[-1] + b + 1.2)
        lens = (0.005, 0.02, 0.1)
        print(f'--- threshold {p} %  closed gain before first burst: {g[int(1.0*SR)]:.1f} dB')
        for s, bl in zip(starts, lens):
            i = int(round(s * SR)); e = i + int(round(bl * SR))
            pre = g[i - 480]
            after = [g[min(len(g) - 1, e + int(t * SR / 1000))] for t in (0.5, 2, 5, 10, 20, 50, 100, 200, 400, 800)]
            during = [g[i + int(t * SR / 1000)] for t in (0.2, 0.5, 1, 2, 5) if t < bl * 1000]
            print(f'burst {bl * 1000:5.0f} ms: pre {pre:6.1f} | during(0.2,0.5,1,2,5ms) ' + ' '.join(f'{v:6.1f}' for v in during) +
                  ' | after(0.5,2,5,10,20,50,100,200,400,800ms) ' + ' '.join(f'{v:6.1f}' for v in after))
