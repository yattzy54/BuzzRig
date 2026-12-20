"""Step 1: onset-aligned band-delta profile (Chug 100 % minus 0 %) vs time, two filters.

usage: uv run --with numpy --with scipy python profile.py RENDERER [tag]
Prints median delta per 10 ms slice for DI and natural notes; writes profile-<tag>.csv.
"""
import csv, sys
import numpy as np
from common9 import *

R = sys.argv[1]; tag = sys.argv[2] if len(sys.argv) > 2 else 'base'
SL = 480  # 10 ms
SLICES = list(range(-2, 30))  # -20..300 ms
rows = []
for series, src, evs in [('di', DI, di_events()), ('nat', NAT, nat_events())]:
    outs = {('thall', c): thall(src, c, series) for c in (0, 100)}
    outs.update({('buzz', c): buzz(R, src, c, series + '_' + tag) for c in (0, 100)})
    for fname, filt in [('fft0', bp_fft), ('causal', bp_causal)]:
        for bk in ('sub_20_60', 'low_60_120', 'body_120_250'):
            lo, hi = BANDS[bk]
            b = {k: filt(v, lo, hi) for k, v in outs.items()}
            for eng in ('thall', 'buzz'):
                for k in SLICES:
                    d = []
                    for n, s, e in evs:
                        a, z = s + k * SL, s + (k + 1) * SL
                        if z > e or a < 0: continue
                        l0 = win_db(b[(eng, 0)], a, z)
                        if l0 < -90: continue
                        d.append(win_db(b[(eng, 100)], a, z) - l0)
                    if d:
                        rows.append(dict(series=series, filter=fname, band=bk, engine=eng,
                                         t_ms=k * 10, n=len(d), median_db=round(float(np.median(d)), 2)))
with open(HERE / f'profile-{tag}.csv', 'w', newline='') as fh:
    w = csv.DictWriter(fh, fieldnames=rows[0].keys()); w.writeheader(); w.writerows(rows)
idx = {(r['series'], r['filter'], r['band'], r['engine'], r['t_ms']): r['median_db'] for r in rows}
for series in ('di', 'nat'):
    for fname in ('fft0', 'causal'):
        for bk in ('sub_20_60', 'low_60_120', 'body_120_250'):
            print(f'{series} {fname} {bk}')
            for eng in ('thall', 'buzz'):
                print(f'  {eng:5s}', ' '.join(f'{idx.get((series, fname, bk, eng, k*10), float("nan")):6.1f}' for k in SLICES))
print('t_ms  ', ' '.join(f'{k*10:6d}' for k in SLICES))
