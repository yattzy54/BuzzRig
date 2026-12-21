#!/usr/bin/env python3
"""08-zuul-ref: attack / hold / release of the gain around 5/20/100 ms bursts, same metric for Zuul and BuzzRig.
Usage: uv run --with numpy python3 08-zuul-ref-tm.py ZREF_DIR [RENDER_BIN OUT_DIR]
 Zuul rows come from ZREF_DIR/timing_t{p}_{x,y}.npy (LAT 32). With RENDER_BIN also renders Legacy/Studio and prints them (LAT 58).
 Metrics (ms after the burst end unless noted): g_pre = closed gain before the burst; att(d) = gain d ms after the burst start;
 t1 = first time gain < -1 dB ('hold'); fall = time from gain<10% of closed (in dB) to <90% of closed."""
import sys, subprocess, importlib.util
from pathlib import Path
import numpy as np
ZREF = Path(sys.argv[1]); sys.argv = [sys.argv[0], str(ZREF)] + sys.argv[2:]
HERE = Path(__file__).parent
s = importlib.util.spec_from_file_location('zt', HERE / '08-zuul-ref-timing.py'); zt = importlib.util.module_from_spec(s); s.loader.exec_module(zt)
c_spec = importlib.util.spec_from_file_location('c', HERE / '00e-rabea-capture.py'); c = importlib.util.module_from_spec(c_spec); c_spec.loader.exec_module(c)
SR = 48000; BL = (0.005, 0.02, 0.1)
starts = [1.5]
for b in BL[:2]: starts.append(starts[-1] + b + 1.2)

def metrics(x, y, lat):
    zt.LAT = lat
    g = zt.db(zt.envelope(x, y)); closed = float(np.median(g[int(.8 * SR):int(1.4 * SR)])); rows = []
    for st, bl in zip(starts, BL):
        i = int(round(st * SR)); e = int(round((st + bl) * SR)); seg = g[e:e + int(.5 * SR)]
        f = lambda th: (np.argmax(seg < th) / SR * 1000) if (seg < th).any() else float('nan')
        att = [g[i + int(t * SR / 1000)] for t in (0.2, 0.5, 1)]
        t1 = f(-1); a = f(closed * .1); b = f(closed * .9)
        rows.append((bl * 1000, closed, att, t1, b - a))
    return rows

def show(tag, rows):
    for bl, cl, att, t1, fall in rows:
        print(f'{tag:20s} burst {bl:4.0f} ms closed {cl:6.1f} dB | att@0.2/0.5/1 ms {att[0]:6.1f} {att[1]:6.1f} {att[2]:6.1f} | hold(<-1dB) {t1:6.1f} ms | fall(10->90%) {fall:5.1f} ms')

if __name__ == '__main__':
    for p in (35, 65):
        x = np.load(ZREF / f'timing_t{p}_x.npy'); y = np.load(ZREF / f'timing_t{p}_y.npy'); show(f'Zuul {p}%', metrics(x, y, 32))
    if len(sys.argv) > 3:
        RENDER, OUT = sys.argv[2], Path(sys.argv[3]); OUT.mkdir(parents=True, exist_ok=True)
        # thresholds chosen from the static table so that the -3 dB crossing matches Zuul (35 %: -52.3, 65 %: -41.4 dBFS)
        cal = {35: {'legacy': -59.5, 'studio': -52.4}, 65: {'legacy': -42.6, 'studio': -41.5}}
        for p in (35, 65):
            x = np.load(ZREF / f'timing_t{p}_x.npy')
            for cfg in ('legacy', 'studio'):
                T = cal[p][cfg]; sets = {'gateThresh': T} if cfg == 'legacy' else {'kgOn': 1, 'kgThresh': T}
                out = OUT / f'tm_{cfg}_{p}.wav'
                subprocess.run([RENDER, '--in', str(ZREF / f'timing_t{p}_in.wav'), '--out', str(out), '--all-off'] + [a for k, v in sets.items() for a in ('--set', f'{k}={v}')], check=True, capture_output=True)
                y = c.read_wav(str(out))[1].astype(np.float64); show(f'{cfg} thr{T} (~Z{p}%)', metrics(x, y, 58))
