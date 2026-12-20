"""Steady tones, Chug 0..100 % step 5: amplitude/phase vs bypass and interior dips.

usage: uv run --with numpy python steady_sweep.py RENDERER OUT_DIR
"""
import csv
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

from common import INPUTS, STEPS, SR, lockin, make_tones, render

renderer, out = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
out.mkdir(parents=True, exist_ok=True)
INPUTS.mkdir(exist_ok=True)
tones = INPUTS / 'tc07_tones.wav'
plan = make_tones(tones)
work = out / 'work'; work.mkdir(exist_ok=True)


def one(c):
    y = render(renderer, tones, work / f'tones_c{c:03d}.wav', chug=c)
    # Steady part: skip 1.0 s (detectors settle, mix smoothing), stop 0.1 s before end.
    return c, [lockin(y[0], f, a + SR, b - SR // 10) for f, lv, a, b in plan], np.max(np.abs(y[0] - y[1]))


with ThreadPoolExecutor(max_workers=7) as pool:
    res = dict((c, (v, lr)) for c, v, lr in pool.map(one, STEPS))

ref = res[0][0]
rows = []
for k, (f, lv, a, b) in enumerate(plan):
    g = np.array([20 * np.log10(abs(res[c][0][k]) / abs(ref[k])) for c in STEPS])
    ph = np.array([np.degrees(np.angle(res[c][0][k] / ref[k])) for c in STEPS])
    lo_end = min(g[0], g[-1])
    dip = g.min() - lo_end
    step = np.max(np.abs(np.diff(g)))
    rows.append(dict(hz=f, level_dbfs=lv, g100_db=round(g[-1], 3), min_db=round(g.min(), 3),
                     min_at=STEPS[int(g.argmin())], below_both_db=round(dip, 3),
                     max_step_db=round(step, 3), ph100_deg=round(ph[-1], 2),
                     max_abs_ph_deg=round(np.max(np.abs(ph)), 2),
                     **{f'g{c:03d}': round(v, 3) for c, v in zip(STEPS, g)},
                     **{f'p{c:03d}': round(v, 2) for c, v in zip(STEPS, ph)}))
with open(out / 'steady-sweep.csv', 'w', newline='') as fh:
    w = csv.DictWriter(fh, fieldnames=rows[0].keys()); w.writeheader(); w.writerows(rows)

bad = [r for r in rows if r['below_both_db'] < -1.0]
print(f'cases {len(rows)}, interior dip >1 dB: {len(bad)}; L-R max {max(v[1] for v in res.values()):.3g}')
for r in sorted(rows, key=lambda r: r['below_both_db'])[:12]:
    print(r['hz'], r['level_dbfs'], 'g100', r['g100_db'], 'min', r['min_db'], '@', r['min_at'],
          'below', r['below_both_db'], 'ph100', r['ph100_deg'])
