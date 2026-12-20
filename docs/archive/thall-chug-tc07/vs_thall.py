"""Per-step error of the BuzzRig change vs the Thall change (TC-06 bands and windows).

usage: python3 vs_thall.py before after   -> vs-thall.csv
"""
import csv
import sys
from statistics import median

STEPS = list(range(5, 101, 5))
PAIRS = [('atk', 'atk_1k_5k'), ('body', 'body_120_250'), ('atk', 'sub_20_60'), ('body', 'sub_20_60'),
         ('body', 'low_60_120')]


def load(d):
    rows = list(csv.DictReader(open(f'{d}/dynamic-sweep.csv')))
    ref = {(r['series'], r['start'], r['window'], r['band']): r for r in rows if r['engine'] == 'thall'}
    return [(r, ref[(r['series'], r['start'], r['window'], r['band'])]) for r in rows
            if r['engine'] == 'buzzrig' and r['floor'] == '0']


def p90(v):
    v = sorted(v); return v[min(len(v) - 1, int(round(0.9 * (len(v) - 1))))]


out = []
for d in sys.argv[1:]:
    data = load(d)
    for wk, bk in PAIRS:
        for c in STEPS:
            err = [abs(float(b[f'd{c:03d}']) - float(t[f'd{c:03d}'])) for b, t in data
                   if b['window'] == wk and b['band'] == bk]
            out.append(dict(build=d, window=wk, band=bk, chug=c, n=len(err),
                            median_db=round(median(err), 3), p90_db=round(p90(err), 3)))
with open('vs-thall.csv', 'w', newline='') as fh:
    w = csv.DictWriter(fh, fieldnames=out[0].keys()); w.writeheader(); w.writerows(out)
for wk, bk in PAIRS:
    print(wk, bk)
    for c in (10, 25, 40, 50, 60, 75, 90, 100):
        line = '  '.join(f"{r['build']}: {r['median_db']:.2f}/{r['p90_db']:.2f}" for r in out
                         if r['window'] == wk and r['band'] == bk and r['chug'] == c)
        print(f'  {c:3d}%  {line}')
