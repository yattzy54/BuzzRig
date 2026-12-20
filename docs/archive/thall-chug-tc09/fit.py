"""Fit proto/ducker parameters to Thall G traces (dB, clipped to [-CLIP, 0])."""
import json, subprocess as sp, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import numpy as np
from scipy import optimize
from common9 import *
from gtrace import gtrace, split
EXE = str(HERE / 'proto' / 'ducker')
TMP = Path(tempfile.mkdtemp())
CLIP = 30.0
SETS = {'probes': HERE/'inputs/probes.wav', 'probes2': HERE/'inputs/probes2.wav', 'nat': NAT, 'di': DI,
        'tempo': GM/'thall-chug-tc06/tempo.wav', 'low': GM/'thall-chug-tc05/inputs/tc05_chug_in.wav'}
CH = [int(c) for c in (sys.argv[1] if len(sys.argv) > 1 else '25,50,100').split(',')]
ref = {}
for name, p in SETS.items():
    x = read_wav(p)[1][0]
    (TMP/f'{name}.f32').write_bytes(x.astype('<f4').tobytes())
    lp, _ = split(x)
    pw = np.convolve(lp**2, np.ones(96)/96, 'valid')[::48]
    for c in CH:
        g, _ = gtrace(x, thall(p, c, name))
        n = min(len(g), len(pw))
        ok = (~np.isnan(g[:n])) & (pw[:n] > 10**(-75/10))
        gd = np.clip(20*np.log10(np.clip(g[:n], 1e-4, None)), -CLIP, 0)
        ref[(name, c)] = (gd, ok)

def run(params, name, c):
    out = TMP/f'o_{name}_{c}_{np.random.randint(1e9)}.f32'
    sp.run([EXE, str(TMP/f'{name}.f32'), str(out), str(c/100)] + [f'{k}={v}' for k, v in params.items()], check=True)
    g = np.frombuffer(out.read_bytes(), '<f4').astype(float); out.unlink()
    g2 = 0.5*(g[:-1] + g[1:])  # align with the 2 ms LS window
    return np.clip(20*np.log10(np.clip(g2, 1e-4, None)), -CLIP, 0)

def score(params, detail=False):
    jobs = list(ref)
    with ThreadPoolExecutor(8) as ex:
        outs = list(ex.map(lambda k: run(params, *k), jobs))
    errs = {}
    for k, gm in zip(jobs, outs):
        gd, ok = ref[k]; n = min(len(gd), len(gm))
        errs[k] = float(np.mean(np.abs(gm[:n] - gd[:n])[ok[:n]]))
    tot = float(np.mean(list(errs.values())))
    return (tot, errs) if detail else tot

MODE = int(next((a.split('=')[1] for a in sys.argv if a.startswith('--mode=')), '0'))
BEST = HERE/f'fit-best-m{MODE}.json'
if MODE == 0:
    KEYS = ['tf', 'tsa', 'tsr', 'k', 'th', 'rg', 'dpp', 't0', 'lam', 'tsm', 'fdet']
    p0 = dict(tf=0.002, tsa=0.010, tsr=0.100, k=1.0, th=-50, rg=17, dpp=0.88, t0=0.025, lam=46, tsm=0.010, fdet=226)
else:
    KEYS = ['tf', 'tsa', 'tsr', 'thr', 'rgr', 'eps', 'tha', 'rga', 'dpp', 't0', 'lam', 'tsm', 'fdet']
    p0 = dict(tf=0.002, tsa=0.010, tsr=0.100, thr=8, rgr=8, eps=1e-4, tha=-60, rga=10, dpp=0.88, t0=0.025, lam=46, tsm=0.010, fdet=1000)
LOG = {'tf', 'tsa', 'tsr', 't0', 'tsm', 'fdet', 'eps'}
if BEST.exists() and '--fresh' not in sys.argv:
    p0.update(json.loads(BEST.read_text()))
p0['mode'] = MODE
def enc(p): return np.array([np.log(p[k]) if k in LOG else p[k] for k in KEYS])
def dec(v): return {'mode': MODE, **{k: float(np.exp(x) if k in LOG else x) for k, x in zip(KEYS, v)}}
best = [score(p0), p0]
print('start', round(best[0], 3), flush=True)
def f(v):
    p = dec(v); s = score(p)
    if s < best[0]:
        best[0], best[1] = s, p; print(round(s, 3), {k: round(x, 5) for k, x in p.items()}, flush=True)
        BEST.write_text(json.dumps(p, indent=1))
    return s
it = int(sys.argv[2]) if len(sys.argv) > 2 else 300
optimize.minimize(f, enc(p0), method='Nelder-Mead', options=dict(maxfev=it, xatol=1e-3, fatol=1e-3, initial_simplex=None))
tot, errs = score(best[1], True)
print('final', round(tot, 3)); [print(' ', k, round(v, 2)) for k, v in sorted(errs.items())]
