"""DI and natural low notes, Chug 0..100 % step 5, BuzzRig and Thall (AU host of TC-05).

Per event: band energy in the attack (0-20 ms) and body (20-100 ms) windows, limited by
the next onset. A knob position is an interior dip when its energy is >1 dB below both
ends (0 % and 100 %) of the same engine.

usage: uv run --with numpy python dynamic_sweep.py RENDERER OUT_DIR [THALL_HOST]
Thall renders are cached in work/thall (they do not depend on the BuzzRig build).
"""
import csv
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

from common import HERE, SR, STEPS, read_wav, render

sys.path.insert(0, str(HERE.parent / 'thall-chug-tc06'))
import measure  # noqa: E402  (onset detector and Thall host wrapper of TC-06)

renderer, out = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
thall = Path(sys.argv[3]).resolve() if len(sys.argv) > 3 else None
out.mkdir(parents=True, exist_ok=True)
work = out / 'work'; work.mkdir(exist_ok=True)
tcache = HERE / 'work' / 'thall'; tcache.mkdir(parents=True, exist_ok=True)

DI = HERE.parent / 'thall-chug/inputs/tc02_di.wav'
NAT = HERE.parent / 'thall-chug-tc05/inputs/tc05_natural.wav'
BANDS = {'sub_20_60': (20, 60), 'low_60_120': (60, 120), 'body_120_250': (120, 250),
         'atk_1k_5k': (1000, 5000)}
WINDOWS = {'atk': (0, 960), 'body': (960, 4800)}

events = {'di': [(n, s, e) for n, s, e in measure.onsets(DI)]}
nat = []
with open(HERE.parent / 'thall-chug-tc05/inputs/natural_slots.csv') as fh:
    for r in csv.DictReader(fh):
        if r['slot'].startswith('nat_'):
            s = int(float(r['start_s']) * SR)
            nat.append((r['slot'], s, s + 3 * SR))
events['nat'] = nat
SRC = {'di': DI, 'nat': NAT}


def bandpass(x, lo, hi):
    n = 1 << int(np.ceil(np.log2(len(x) + 8192)))
    X = np.fft.rfft(x, n)
    f = np.fft.rfftfreq(n, 1 / SR)
    # 4th-order Butterworth-like magnitude edges (zero phase).
    m = 1 / np.sqrt(1 + (lo / np.maximum(f, 1e-3)) ** 8) / np.sqrt(1 + (f / hi) ** 8)
    return np.fft.irfft(X * m, n)[:len(x)]


def metrics(y, evs):
    b = {k: bandpass(y, *v) for k, v in BANDS.items()}
    res = {}
    for name, s, e in evs:
        for wk, (wa, wb) in WINDOWS.items():
            a, z = s + wa, min(e, s + wb)
            if z - a < 240:
                continue
            for bk, sig in b.items():
                res[(name, s, wk, bk)] = 10 * np.log10(np.mean(sig[a:z] ** 2) + 1e-20)
    return res


def buzz(job):
    series, c = job
    y = render(renderer, SRC[series], work / f'{series}_c{c:03d}.wav', chug=c,
               extra=['--compensate-latency'])
    return series, 'buzzrig', c, metrics(y[0], events[series])


def th(job):
    series, c = job
    p = tcache / f'{series}_c{c:03d}.wav'
    if not p.exists():
        measure.ref_render(SRC[series], p, c, str(thall))
    return series, 'thall', c, metrics(read_wav(p)[1][0], events[series])


jobs = [(s, c) for s in SRC for c in STEPS]
with ThreadPoolExecutor(max_workers=7) as pool:
    results = list(pool.map(buzz, jobs))
if thall:  # the AU host is run one process at a time, as in TC-05
    results += [th(j) for j in jobs]

data = {}
for series, eng, c, m in results:
    for key, v in m.items():
        data.setdefault((series, eng) + key, {})[c] = v

rows = []
for key, curve in data.items():
    g = np.array([curve[c] for c in STEPS])
    rel = g - g[0]
    floor = g.max() < -90  # silent windows: not judged
    lo_end = min(rel[0], rel[-1])
    rows.append(dict(series=key[0], engine=key[1], event=key[2], start=key[3], window=key[4],
                     band=key[5], level0_db=round(g[0], 2), d100_db=round(rel[-1], 3),
                     min_db=round(rel.min(), 3), min_at=STEPS[int(rel.argmin())],
                     below_both_db=round(rel.min() - lo_end, 3),
                     max_step_db=round(np.max(np.abs(np.diff(rel))), 3), floor=int(floor),
                     **{f'd{c:03d}': round(v, 3) for c, v in zip(STEPS, rel)}))
with open(out / 'dynamic-sweep.csv', 'w', newline='') as fh:
    w = csv.DictWriter(fh, fieldnames=rows[0].keys()); w.writeheader(); w.writerows(rows)

for eng in ('buzzrig', 'thall'):
    sel = [r for r in rows if r['engine'] == eng and not r['floor']]
    if not sel:
        continue
    bad = [r for r in sel if r['below_both_db'] < -1.0]
    print(f'{eng}: windows {len(sel)}, interior dips >1 dB: {len(bad)}')
    for (wk, bk) in sorted({(r['window'], r['band']) for r in bad}):
        sub = [r for r in bad if (r['window'], r['band']) == (wk, bk)]
        worst = min(sub, key=lambda r: r['below_both_db'])
        print(f'  {wk:4s} {bk:13s} n={len(sub):3d} worst {worst["below_both_db"]} @ {worst["min_at"]}% '
              f'({worst["series"]} {worst["event"]} {worst["start"]}, d100 {worst["d100_db"]})')
