"""00d-tc09-a: verdicts over accept-<TAG>.csv (produced by docs/archive/thall-chug-tc09/accept.py).
Targets fixed before the run (BACKLOG 00d-tc09, README M1): TC-09 median<=1.5, p90<=3 dB (sub 20-60, low 60-120);
M1 Legacy median<=1, p95<=3 dB. Exit 1 on any FAIL.  usage: python3 -I 00d-tc09-a.py NEW.csv [REF.csv]
"""
import csv, math, sys
from collections import defaultdict
def pct(v, q):
    v = sorted(v); return v[max(0, math.ceil(q * len(v)) - 1)]
def load(p): return list(csv.DictReader(open(p)))
new = load(sys.argv[1])
if len(sys.argv) > 2:
    ref = {(r['series'], r['chug'], r['filter'], r['event'], r['start'], r['window'], r['band']): r['err_db'] for r in load(sys.argv[2])}
    cur = {(r['series'], r['chug'], r['filter'], r['event'], r['start'], r['window'], r['band']): r['err_db'] for r in new}
    d = [abs(float(cur[k]) - float(ref[k])) for k in cur if k in ref]
    print(f'vs ref: rows new={len(cur)} ref={len(ref)} common={len(d)} max|diff|={max(d):.4f} dB')
G = defaultdict(list)
for r in new:
    G[(r['filter'], r['series'], r['window'], r['band'])].append(abs(float(r['err_db'])))
fails = 0
print('filter series window band n median p90 p95 | TC09(med<=1.5,p90<=3) M1(med<=1,p95<=3)')
for k, e in sorted(G.items()):
    med, p90, p95 = pct(e, .5), pct(e, .9), pct(e, .95)
    low = k[3] in ('sub_20_60', 'low_60_120')
    tc9 = ('PASS' if med <= 1.5 and p90 <= 3 else 'FAIL') if low else '-'
    m1 = 'PASS' if med <= 1 and p95 <= 3 else 'FAIL'
    fails += (tc9 == 'FAIL') + (m1 == 'FAIL')
    print(f'{k[0]:6s} {k[1]:5s} {k[2]:7s} {k[3]:12s} n={len(e):3d} {med:5.2f} {p90:5.2f} {p95:5.2f} | {tc9} {m1}')
for f in ('fft0', 'causal'):
    for c in (25, 50, 75, 100):
        e = [abs(float(r['err_db'])) for r in new if r['filter'] == f and int(r['chug']) == c and r['band'] in ('sub_20_60', 'low_60_120')]
        print(f'{f} chug{c} 20-120Hz n={len(e)} med={pct(e,.5):.2f} p90={pct(e,.9):.2f} p95={pct(e,.95):.2f}')
print('FAIL cells:', fails); sys.exit(1 if fails else 0)
