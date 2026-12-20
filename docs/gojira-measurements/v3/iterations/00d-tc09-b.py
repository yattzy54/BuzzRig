"""00d-tc09-b: repeatability of the Thall reference (thall_host, headless AU) for TC-09.
Criterion fixed before the run: per-event repeatability of the Chug-100 vs Chug-0 band change,
p95 |dA-dB| <= 0.5 dB (<= 1/3 of the 1.5 dB median target) in 20-60 Hz, 0-20 ms, for nat and low.
usage: python3 -I 00d-tc09-b.py OUTDIR   (renders into OUTDIR only; the work/ cache is read-only here)
"""
import sys, math, csv, hashlib
from pathlib import Path
sys.path.insert(0, 'docs/archive/thall-chug-tc09')
import numpy as np
from common9 import *
import measure
out = Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)
H = str(HERE / 'thall_host')
LOW = GM / 'thall-chug-tc05/inputs/tc05_chug_in.wav'
def low_events():
    return [(r['slot'], int(float(r['start_s']) * SR), int(float(r['start_s']) * SR) + 2 * SR)
            for r in csv.DictReader(open(GM / 'thall-chug-tc05/inputs/chug_slots.csv'))]
SER = {'nat': (NAT, nat_events()), 'low': (LOW, low_events())}
def pct(v, q): v = sorted(v); return v[max(0, math.ceil(q * len(v)) - 1)]
def sha(p): return hashlib.sha256(Path(p).read_bytes()).hexdigest()[:12]
W = {'w0_20': (0, 960), 'w20_100': (960, 4800)}
fails = 0
for ser, (src, evs) in SER.items():
    R = {}
    for run in ('A', 'B'):
        for c in (0, 100):
            p = out / f'thall_{ser}_{run}_c{c:03d}.wav'
            if not p.exists(): measure.ref_render(src, p, c, H)
            R[(run, c)] = read_wav(p)[1][0]
    for c in (0, 100): R[('cache', c)] = read_wav(WORK / f'thall_{ser}_c{c:03d}.wav')[1][0]
    print(f'{ser}: sha A c0/c100 {sha(out/f"thall_{ser}_A_c000.wav")}/{sha(out/f"thall_{ser}_A_c100.wav")}  B {sha(out/f"thall_{ser}_B_c000.wav")}/{sha(out/f"thall_{ser}_B_c100.wav")}  cache {sha(WORK/f"thall_{ser}_c000.wav")}/{sha(WORK/f"thall_{ser}_c100.wav")}')
    for k in ('c0', 'c100'):
        c = int(k[1:]); same = np.array_equal(R[('A', c)], R[('B', c)]); print(f'  A==B bytes at chug {c}: {same}; max|A-B|={np.max(np.abs(R[("A",c)]-R[("B",c)])):.3e}; max|A-cache|={np.max(np.abs(R[("A",c)]-R[("cache",c)])):.3e}')
    for bk in ('sub_20_60', 'low_60_120'):
        lo, hi = BANDS[bk]
        Bd = {r: bp_fft(R[r], lo, hi) for r in R}
        for wk, (a, z) in W.items():
            dAB, dAC = [], []
            for n, s, e in evs:
                A, Z = s + a, min(e, s + z)
                if Z - A < 240: continue
                d = {r: win_db(Bd[(r, 100)], A, Z) - win_db(Bd[(r, 0)], A, Z) for r in ('A', 'B', 'cache')}
                if max(win_db(Bd[('A', 0)], A, Z), -90) <= -90: continue
                dAB.append(abs(d['A'] - d['B'])); dAC.append(abs(d['A'] - d['cache']))
            ok = pct(dAB, .95) <= .5 if (bk, wk) == ('sub_20_60', 'w0_20') else None
            if ok is False: fails += 1
            print(f'  {bk:10s} {wk:8s} n={len(dAB):3d} |A-B| med={pct(dAB,.5):.3f} p95={pct(dAB,.95):.3f} max={max(dAB):.3f} | |A-cache| p95={pct(dAC,.95):.3f} max={max(dAC):.3f}  {"" if ok is None else ("PASS" if ok else "FAIL")}')
sys.exit(1 if fails else 0)
