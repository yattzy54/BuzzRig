"""TC-09 acceptance: error of the low-band energy change (Chug c vs 0 %) against Thall.

Bands 20-60 / 60-120 Hz (plus 120-250 and 1-5 kHz as TC-06 guards), windows 0-20 / 20-100 ms
limited by the next onset, Chug 25/50/75/100. Series: di (TC-02 DI, 81 onsets), tempo (TC-06
palm-mute series, -18/-30 dBFS), low (TC-05 chug set, 30 notes), nat (TC-05 natural notes).
Primary band filter: zero-phase FFT (as TC-07); causal Butterworth as a cross-check.

usage: uv run --with numpy --with scipy python accept.py RENDERER TAG
writes accept-TAG.csv (per case) and prints median / p90 per series and band.
"""
import csv, sys
from concurrent.futures import ThreadPoolExecutor
import numpy as np
from common9 import *

R, TAG = sys.argv[1], sys.argv[2]
POS = (25, 50, 75, 100)
WIN = {'w0_20': (0, 960), 'w20_100': (960, 4800)}
TEMPO = GM / 'thall-chug-tc06/tempo.wav'
LOW = GM / 'thall-chug-tc05/inputs/tc05_chug_in.wav'

def low_events():
    out = []
    for r in csv.DictReader(open(GM / 'thall-chug-tc05/inputs/chug_slots.csv')):
        s = int(float(r['start_s']) * SR); out.append((r['slot'], s, s + 2 * SR))
    return out

def tempo_events():
    ev = []
    for bpm in (120, 180, 240):
        pos = 0
        pass
    # rebuild exactly as measure.tempo_input (deterministic layout)
    import math
    x_len = 0
    for bpm in (120, 180, 240):
        for level in (-30, -18):
            x_len += int(.3 * SR); interval = round(SR * 15 / bpm)
            for i in range(8):
                is_open = i in (3, 7); n = interval if i != 7 else int(.3 * SR)
                ev.append((f'{bpm}bpm_{level}_{"open" if is_open else "mute"}_{i}', x_len, x_len + n)); x_len += n
    return ev

SERIES = {'di': (DI, di_events()), 'tempo': (TEMPO, tempo_events()), 'low': (LOW, low_events()),
          'nat': (NAT, nat_events())}

def metrics(y, evs, filt):
    res = {}
    for bk, (lo, hi) in BANDS.items():
        b = filt(y, lo, hi)
        for n, s, e in evs:
            for wk, (a, z) in WIN.items():
                A, Z = s + a, min(e, s + z)
                if Z - A < 240: continue
                res[(n, s, wk, bk)] = win_db(b, A, Z)
    return res

def job(args):
    ser, eng, c = args
    src, evs = SERIES[ser]
    y = thall(src, c, ser) if eng == 'thall' else buzz(R, src, c, f'{ser}_{TAG}')
    return ser, eng, c, {f: metrics(y, evs, fn) for f, fn in (('fft0', bp_fft), ('causal', bp_causal))}

jobs = [(s, 'buzz', c) for s in SERIES for c in (0,) + POS]
with ThreadPoolExecutor(6) as ex:
    res = list(ex.map(job, jobs))
res += [job((s, 'thall', c)) for s in SERIES for c in (0,) + POS]
D = {(s, e, c): m for s, e, c, m in res}
rows = []
for ser in SERIES:
    for c in POS:
        for f in ('fft0', 'causal'):
            for k, v in D[(ser, 'buzz', c)][f].items():
                t0 = D[(ser, 'thall', 0)][f][k]; b0 = D[(ser, 'buzz', 0)][f][k]
                if max(t0, b0) < -90: continue
                tr = D[(ser, 'thall', c)][f][k] - t0; br = v - b0
                rows.append(dict(series=ser, chug=c, filter=f, event=k[0], start=k[1], window=k[2], band=k[3],
                                 level0_db=round(b0, 2), thall_db=round(tr, 2), buzz_db=round(br, 2), err_db=round(br - tr, 2)))
with open(HERE / f'accept-{TAG}.csv', 'w', newline='') as fh:
    w = csv.DictWriter(fh, fieldnames=rows[0].keys()); w.writeheader(); w.writerows(rows)

def stat(sel):
    e = np.sort(np.abs([r['err_db'] for r in sel]))
    return f'{np.median(e):5.2f} / {e[int(np.ceil(.9 * len(e))) - 1]:5.2f} (n={len(e)})'
for f in ('fft0', 'causal'):
    print(f'== {f}: median / p90 |error|, dB, Chug 25-100')
    for ser in SERIES:
        for wk in WIN:
            line = []
            for bk in BANDS:
                sel = [r for r in rows if r['filter'] == f and r['series'] == ser and r['window'] == wk and r['band'] == bk]
                line.append(f'{bk[:8]} {stat(sel)}')
            print(f'  {ser:5s} {wk:7s}', ' | '.join(line))
    sel100 = [r for r in rows if r['filter'] == f and r['chug'] == 100 and r['band'] in ('sub_20_60', 'low_60_120')]
    print('  Chug 100 only, 20-120 Hz, all series/windows:', stat(sel100))
