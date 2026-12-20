#!/usr/bin/env python3
"""OD/DRT absolute level vs Gojira X V2 (S3.wav segments): our render with mapped settings vs reference segments.csv.
usage: pedal_levels.py BIN OUTDIR [cases-regex]   -> prints table (freq x level) ref / ours / delta, writes OUTDIR/pedal-levels.csv"""
import csv, re, subprocess, sys
from pathlib import Path
import numpy as np, soundfile as sf

G = Path(__file__).resolve().parents[2]
RUN = G / 'v2/runs/2026-12-19-v2'
BIN, OUT = Path(sys.argv[1]), Path(sys.argv[2]); OUT.mkdir(parents=True, exist_ok=True)
PAT = re.compile(sys.argv[3] if len(sys.argv) > 3 else r'^pedal_(17|21)_[0-9.]+(_level)?_[0-9.]+$')
S3 = G / 'v2/inputs/synthetic/S3.wav'

plan = {r['case']: r for r in csv.DictReader(open(RUN / 'plan.csv')) if PAT.match(r['case'])}
segs = {}
for r in csv.DictReader(open(RUN / 'metrics/segments.csv')):
    if r['case'] in plan and r['channel'] == 'L':
        segs.setdefault(r['case'], []).append((int(r['start_sample']), int(r['end_sample']), r['description'], float(r['rms_dbfs'])))

def ours(params):
    p = {int(k): float(v) for k, v in (x.split('=') for x in params.split(';'))}
    s = {'preFxSecOn': 1}
    if p.get(17):
        s.update(odOn=1, odDrive=p[18] * 10, odLevel=p[19] * 10, odTone=p[20] * 10)
    if p.get(21):
        s.update(drtOn=1, drtDist=p[22] * 10, drtLevel=p[23] * 10, drtFilter=p[24] * 10)
    return s

rows = []
for case in sorted(plan):
    if case not in segs:
        continue
    out = OUT / f'{case}.wav'
    cmd = [str(BIN), '--in', str(S3), '--out', str(out), '--all-off', '--compensate-latency', '--quiet']
    for k, v in ours(plan[case]['requested_parameters']).items():
        cmd += ['--set', f'{k}={v:g}']
    subprocess.run(cmd, check=True, capture_output=True)
    y, sr = sf.read(out, always_2d=True); y = y[:, 0]
    for a, b, d, ref in segs[case]:
        o = 20 * np.log10(np.sqrt(np.mean(y[a:b] ** 2)) + 1e-12)
        rows.append({'case': case, 'segment': d, 'ref_rms_dbfs': round(ref, 2), 'ours_rms_dbfs': round(o, 2), 'delta_db': round(o - ref, 2)})
with open(OUT / 'pedal-levels.csv', 'w', newline='') as f:
    w = csv.DictWriter(f, list(rows[0])); w.writeheader(); w.writerows(rows)
for r in rows:
    if r['segment'].startswith(('[220]', '[82]', '[110]', '[1000]')) and any(t in r['segment'] for t in ('-60 ', '-36 ', '-18 ', '-6 ')):
        print(f"{r['case']:28s} {r['segment']:18s} ref {r['ref_rms_dbfs']:7.2f} ours {r['ours_rms_dbfs']:7.2f}  Δ {r['delta_db']:+6.2f}")
