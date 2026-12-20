"""Fit proto/ducker (ratio mode) directly on the TC-09 acceptance error.
Objective: mean over (series, window, band in 20-60/60-120/120-250) of median + 0.5*p90 of
|error| over Chug 25/50/75/100, plus 0.25 * G-trace error on the click probes.
usage: uv run --with numpy --with scipy python fit2.py START.json OUT.json MAXFEV"""
import json, subprocess as sp, sys, tempfile, csv
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import numpy as np
from scipy import optimize
from common9 import *
from gtrace import gtrace, split
EXE = PROTO
TMP = Path(tempfile.mkdtemp())
POS = (25, 50, 75, 100)
B3 = {k: BANDS[k] for k in ('sub_20_60', 'low_60_120', 'body_120_250', 'atk_1k_5k')}
W = {'w0_20': (0, 960), 'w20_100': (960, 4800)}
def low_events():
    return [(r['slot'], int(float(r['start_s'])*SR), int(float(r['start_s'])*SR) + 2*SR)
            for r in csv.DictReader(open(GM/'thall-chug-tc05/inputs/chug_slots.csv'))]
def tempo_events():
    ev, n0 = [], 0
    for bpm in (120, 180, 240):
        for lv in (-30, -18):
            n0 += int(.3*SR); itv = round(SR*15/bpm)
            for i in range(8):
                n = itv if i != 7 else int(.3*SR); ev.append((f'{bpm}_{lv}_{i}', n0, n0+n)); n0 += n
    return ev
SETS = {'di': (DI, di_events()), 'tempo': (GM/'thall-chug-tc06/tempo.wav', tempo_events()),
        'low': (GM/'thall-chug-tc05/inputs/tc05_chug_in.wav', low_events())}

def fftbank(y):
    n = 1 << int(np.ceil(np.log2(len(y) + 8192))); Y = np.fft.rfft(y, n); f = np.fft.rfftfreq(n, 1/SR)
    out = {}
    for k, (lo, hi) in B3.items():
        m = 1/np.sqrt(1 + (lo/np.maximum(f, 1e-3))**8)/np.sqrt(1 + (f/hi)**8)
        out[k] = np.fft.irfft(Y*m, n)[:len(y)]
    return out
def winE(y, evs):
    b = fftbank(y); r = {}
    for bk, v in b.items():
        c = np.concatenate([[0], np.cumsum(v**2)])
        for n, s, e in evs:
            for wk, (a, z) in W.items():
                A, Z = s+a, min(e, s+z)
                if Z - A >= 240: r[(n, s, wk, bk)] = 10*np.log10((c[Z]-c[A])/(Z-A) + 1e-20)
    return r
X = {}; REF = {}
for name, (src, evs) in SETS.items():
    x = read_wav(src)[1][0]; (TMP/f'{name}.f32').write_bytes(x.astype('<f4').tobytes())
    t0 = winE(thall(src, 0, name), evs)
    for c in POS:
        tc = winE(thall(src, c, name), evs)
        REF[(name, c)] = {k: tc[k] - t0[k] for k in tc if t0[k] > -90}
    X[name] = (x, evs, t0)
# click probe G traces (c 25/50/100)
px = read_wav(HERE/'inputs/probes2.wav')[1][0]; (TMP/'p2.f32').write_bytes(px.astype('<f4').tobytes())
PG = {}
for c in (25, 50, 100):
    g, _ = gtrace(px, thall(HERE/'inputs/probes2.wav', c, 'probes2')); PG[c] = np.clip(20*np.log10(np.clip(g, 1e-4, None)), -30, 0)

def runp(params, inp, c, audio):
    out = TMP/f'o{np.random.randint(1e9)}.f32'
    sp.run([EXE, str(inp), str(out), str(c/100)] + [f'{k}={v}' for k, v in {**params, 'audio': int(audio)}.items()], check=True)
    v = np.frombuffer(out.read_bytes(), '<f4').astype(float); out.unlink(); return v

def one(args):
    params, name, c = args
    x, evs, t0 = X[name]
    y = runp(params, TMP/f'{name}.f32', c, True); y0 = winE(x, evs)  # proto at 0 % == dry input
    e = winE(y, evs); ref = REF[(name, c)]
    return name, c, {k: (e[k] - y0[k]) - ref[k] for k in ref}
Y0 = {}
def score(params, detail=False):
    jobs = [(params, n, c) for n in SETS for c in POS]
    with ThreadPoolExecutor(8) as ex: res = list(ex.map(one, jobs))
    terms = []; det = {}
    for name in SETS:
        for wk in W:
            for bk in B3:
                v = np.sort(np.abs([d[k] for n, c, d in res if n == name for k in d if k[2] == wk and k[3] == bk]))
                med, p90 = np.median(v), v[int(np.ceil(.9*len(v)))-1]
                det[(name, wk, bk)] = (round(med, 2), round(p90, 2)); terms.append(med + 0.5*p90 + 2*max(0, med-1.5) + max(0, p90-3))
    gerr = []
    for c in (25, 50, 100):
        g = runp(params, TMP/'p2.f32', c, False); g = np.clip(20*np.log10(np.clip(0.5*(g[:-1]+g[1:]), 1e-4, None)), -30, 0)
        n = min(len(g), len(PG[c])); ok = ~np.isnan(PG[c][:n]); gerr.append(np.mean(np.abs(g[:n]-PG[c][:n])[ok]))
    tot = float(np.mean(terms) + 0.25*np.mean(gerr))
    return (tot, det, gerr) if detail else tot

if __name__ == '__main__':
    p0 = json.loads(Path(sys.argv[1]).read_text()); out = Path(sys.argv[2]); fev = int(sys.argv[3])
    KEYS = ['tf', 'tsa', 'tsr', 'thr', 'rgr', 'eps', 'tha', 'rga', 'dpp', 't0', 'lam', 'tsm', 'fdet', 'tga']
    if p0.get('mode', 1) == 2: KEYS += ['tsa2', 'tsr2', 'supth', 'suprg', 'supfloor']
    LOG = {'tf', 'tsa', 'tsr', 't0', 'tsm', 'fdet', 'eps', 'tga', 'tsa2', 'tsr2'}
    enc = lambda p: np.array([np.log(p[k]) if k in LOG else p[k] for k in KEYS])
    dec = lambda v: {**p0, **{k: float(np.exp(x) if k in LOG else x) for k, x in zip(KEYS, v)}}
    best = [score(p0), p0]; print('start', round(best[0], 3), flush=True)
    def f(v):
        p = dec(v); s = score(p)
        if s < best[0]:
            best[0], best[1] = s, p; out.write_text(json.dumps(p, indent=1)); print(round(s, 3), flush=True)
        return s
    if fev: optimize.minimize(f, enc(p0), method='Nelder-Mead', options=dict(maxfev=fev, xatol=1e-3, fatol=1e-3))
    tot, det, gerr = score(best[1], True); print('final', round(tot, 3), 'gerr', np.round(gerr, 2))
    for k, v in det.items(): print(' ', k, v)
