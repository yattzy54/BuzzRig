#!/usr/bin/env python3
"""Fit Rust cab (preset 1) cascade to Gojira RST Dynamic 57 (S1, pos 0.3). Model + render verification.
usage: cabfit.py BIN [model|fit|render PARAMS]"""
import os, subprocess, sys
from pathlib import Path
import numpy as np, soundfile as sf
from scipy.signal import lfilter
from scipy.optimize import minimize
G = Path('/Users/mamontov/Nextcloud/BuzzOuter/ReaperProjects/Pitch/docs/archive')
RAW = G / 'v2/runs/2026-12-19-v2/raw/reference'; SYN = G / 'v2/inputs/synthetic'; SR = 48000
W = Path('/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/w'); BIN = sys.argv[1]; MODE = sys.argv[2]
TH = [40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000]
F = np.fft.rfftfreq(65536, 1 / SR)
def irspec(h):
    H = np.abs(np.fft.rfft(h[:16384], 65536)) ** 2
    return np.array([10 * np.log10(H[(F >= b * 2 ** (-1 / 6)) & (F < b * 2 ** (1 / 6))].mean() + 1e-30) for b in TH])
def rd(p): x, _ = sf.read(str(p), always_2d=True); return x[:, 0]
REFS = irspec(rd(RAW / 's3_micL_rst_dynamic57.wav')[48000 - 64:])
def render(env=None):
    out = W / 'cab1.wav'; e = dict(os.environ); e.pop('RST_CAB', None)
    if env: e['RST_CAB'] = env
    subprocess.run([BIN, '--in', str(SYN / 'S1.wav'), '--out', str(out), '--all-off', '--compensate-latency', '--quiet',
                    '--set', 'cabSecOn=1', '--set', 'cabAOn=1', '--set', 'cabBOn=0', '--set', 'cabAMicPos=0.3', '--set', 'cabAMicDist=0',
                    '--set', 'cabALevel=0', '--set', 'cabAPan=0', '--set', 'cabAPhase=0', '--set', 'ampCabLink=0', '--cab-preset', 'A=1'],
                   env=e, check=True, capture_output=True)
    return irspec(rd(out)[48000 - 64:])
# --- RBJ biquads (as DualCabIR::Biquad)
def hpf(f, q):
    w = 2 * np.pi * f / SR; c, s = np.cos(w), np.sin(w); al = s / (2 * max(.2, q)); a0 = 1 + al
    return np.array([(1 + c) / 2, -(1 + c), (1 + c) / 2]) / a0, np.array([1, -2 * c / a0, (1 - al) / a0])
def lpf(f, q):
    w = 2 * np.pi * f / SR; c, s = np.cos(w), np.sin(w); al = s / (2 * max(.2, q)); a0 = 1 + al
    return np.array([(1 - c) / 2, 1 - c, (1 - c) / 2]) / a0, np.array([1, -2 * c / a0, (1 - al) / a0])
def peak(f, q, g):
    A = 10 ** (g / 40); w = 2 * np.pi * f / SR; c, s = np.cos(w), np.sin(w); al = s / (2 * max(.2, q)); a0 = 1 + al / A
    return np.array([1 + al * A, -2 * c, 1 - al * A]) / a0, np.array([1, -2 * c / a0, (1 - al / A) / a0])
def lshelf(f, q, g):
    A = 10 ** (g / 40); w = 2 * np.pi * f / SR; c, s = np.cos(w), np.sin(w); al = s / (2 * max(.2, q)); sA = 2 * np.sqrt(A) * al
    a0 = (A + 1) + (A - 1) * c + sA
    return (np.array([A * ((A + 1) - (A - 1) * c + sA), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sA)]) / a0,
            np.array([1, -2 * ((A - 1) + (A + 1) * c) / a0, ((A + 1) + (A - 1) * c - sA) / a0]))
def hshelf(f, q, g):
    A = 10 ** (g / 40); w = 2 * np.pi * f / SR; c, s = np.cos(w), np.sin(w); al = s / (2 * max(.2, q)); sA = 2 * np.sqrt(A) * al
    a0 = (A + 1) - (A - 1) * c + sA
    return (np.array([A * ((A + 1) + (A - 1) * c + sA), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sA)]) / a0,
            np.array([1, 2 * ((A - 1) - (A + 1) * c) / a0, ((A + 1) - (A - 1) * c - sA) / a0]))
N = int(round(SR * .021))
def base_ir():
    x = np.zeros(N); x[0] = 1
    for d, g in ((.00042, -.22), (.00115, .14), (.0026, -.07), (.0049, .035)): x[int(SR * d)] = g
    return x
CUR = [82, .85, 82, .70, 110, 2.2, 5.2, 410, 1.1, -5.0, 2650, 1.8, 6.2, 4100, 3.4, -7.5, 5100, .8, -9.0, 5600, .85, 6100, .70]
def cascade(p, x):
    for b, a in (hpf(p[0], p[1]), hpf(p[2], p[3]), peak(*p[4:7]), peak(*p[7:10]), peak(*p[10:13]), peak(*p[13:16]),
                 hshelf(*p[16:19]), lpf(p[19], p[20]), lpf(p[21], p[22])):
        x = lfilter(b, a, x)
    return x
def post(x):  # mic EQ pos .3 dist 0, cab HPF 75 / LPF 11500
    x = np.concatenate([x, np.zeros(16384 - len(x))])
    for b, a in (hpf(75, .707), lpf(11500, .707), hshelf(2200, .7, (0.25 - .3) * 18 - .3 * 4), peak(3500, 1.4, -.3 * 7.5), lshelf(210, .7, 2.0)):
        x = lfilter(b, a, x)
    return x
def model(p):
    h = cascade(p, base_ir()); h *= 0.38 * 10 ** (-2.5 / 20) / np.sqrt(np.sum(h ** 2))
    return irspec(post(h))
def fmt(v): return ' '.join(f'{b}:{x:+5.1f}' for b, x in zip(TH, v))
if MODE == 'model':
    r = render(); m = model(CUR)
    print('render−ref', fmt(r - REFS)); print('model−ref ', fmt(m - REFS)); print('model−rend', fmt(m - r))
elif MODE == 'render':
    r = render(sys.argv[3]); print('render−ref', fmt(r - REFS))
elif MODE == 'fit':
    wts = np.array([0.3 if b < 50 else (1.0 if b <= 6300 else 0.5) for b in TH])
    r0 = render(); corr = r0 - model(CUR)   # model error (noise tail etc.), kept constant
    if os.environ.get('KEEP_HIGHS'):   # conservative: match reference up to 630 Hz, keep our current response from 800 Hz up
        REFS[:] = np.where(np.array(TH) <= 630, REFS, r0)
    def cost(q):
        p = list(q)
        if min(p[1], p[3], p[5], p[8], p[11], p[14], p[17], p[20], p[22]) < .3: return 1e9
        d = model(p) + corr - REFS
        return float(np.sum(wts * d ** 2))
    BND = [(50, 110), (.5, 1.2), (50, 110), (.5, 1.2), (80, 160), (.5, 3), (0, 10), (250, 1000), (.5, 3), (-10, 0), (1500, 4000), (.5, 3), (-3, 10),
           (3000, 6000), (1, 5), (-15, 0), (3000, 8000), (.5, 1), (-15, 0), (4000, 12000), (.5, 1.2), (4000, 12000), (.5, 1.2)]
    cost0 = cost
    def cost(q):
        if any(v < lo or v > hi for v, (lo, hi) in zip(q, BND)): return 1e9
        reg = sum(((v - c) / (hi - lo)) ** 2 for v, c, (lo, hi) in zip(q, CUR, BND))
        return cost0(q) + 20 * reg
    best = minimize(cost, np.array(CUR, float), method='Powell', bounds=BND, options=dict(maxiter=50000, xtol=1e-3, ftol=1e-5))
    best = minimize(cost, best.x, method='Nelder-Mead', options=dict(maxiter=20000, maxfev=20000, xatol=1e-3, fatol=1e-5, adaptive=True))
    p = best.x
    print('cost', cost(CUR), '->', best.fun)
    print('params', ','.join(f'{v:.4g}' for v in p))
    print('fit−ref   ', fmt(model(p) + corr - REFS))
