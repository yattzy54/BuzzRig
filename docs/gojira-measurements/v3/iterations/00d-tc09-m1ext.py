# 00d-tc09 extended M1: Chug 5..100 % step 5, windows 0-20 / 20-100 / 100-300 ms (bounded by next onset),
# bands 20-60, 60-120, 20-120, 100-200, 120-250, 250-500, 1000-5000 Hz (FFT zero-phase filter only, one method).
# Error = (BuzzRig(c)-BuzzRig(0)) - (Thall(c)-Thall(0)) of window RMS in dB; floor: skip cell if max(level0 thall, level0 buzz) < -90 dB.
# usage (from docs/archive/thall-chug-tc09): uv run --with numpy --with scipy python <this> RENDERER TAG
import sys, csv
R, TAG = sys.argv[1], sys.argv[2]; sys.argv = ['x', 'none', 'none']; sys.path.insert(0, '.')
import numpy as np
src = open('accept.py').read().split("def metrics")[0].replace("R, TAG = sys.argv[1], sys.argv[2]", "R,TAG='none','none'")
ns = {}; exec(compile(src, 'acc', 'exec'), ns)
from common9 import *
SER = ns['SERIES']
POS = list(range(5, 101, 5)); WIN = {'w0_20': (0, 960), 'w20_100': (960, 4800), 'w100_300': (4800, 14400)}
B = {'b20_60': (20, 60), 'b60_120': (60, 120), 'b20_120': (20, 120), 'b100_200': (100, 200), 'b120_250': (120, 250), 'b250_500': (250, 500), 'b1k_5k': (1000, 5000)}
FLOOR = -90.0
def lv(y, evs):
    o = {}
    for bk, (lo, hi) in B.items():
        b = bp_fft(y, lo, hi)
        for n, s, e in evs:
            for wk, (a, z) in WIN.items():
                A, Z = s + a, min(e, s + z)
                if Z - A < 240: continue
                o[(n, s, wk, bk)] = win_db(b, A, Z)
    return o
rows = []
for ser, (path, evs) in SER.items():
    T = {c: lv(thall(path, c, ser), evs) for c in (0,) + tuple(POS)}
    Bz = {c: lv(buzz(R, path, c, f'{ser}_{TAG}'), evs) for c in (0,) + tuple(POS)}
    for c in POS:
        for k, v in Bz[c].items():
            t0, b0 = T[0][k], Bz[0][k]
            if max(t0, b0) < FLOOR: rows.append((ser, c, k, None)); continue
            rows.append((ser, c, k, (v - b0) - (T[c][k] - t0)))
    print('done', ser, flush=True)
with open(HERE / f'm1ext-{TAG}.csv', 'w', newline='') as f:
    w = csv.writer(f); w.writerow(['series', 'chug', 'event', 'start', 'window', 'band', 'err_db'])
    for ser, c, k, e in rows: w.writerow([ser, c, k[0], k[1], k[2], k[3], '' if e is None else round(e, 3)])
