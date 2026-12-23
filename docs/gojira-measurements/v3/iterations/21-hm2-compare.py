#!/usr/bin/env python3
"""21-hm2: the C++ core against the captured sets, criteria H1-H8 of 21-hm2.md.
  python3 21-hm2-compare.py WORK v1|w|v3|flat [--details]   (WORK from 21-hm2-capture.py, needs clang++)
  --details prints one TSV row per H3/H5 stimulus. Compare v3 and flat in order to isolate tone controls."""
import pickle, subprocess, sys
from pathlib import Path
import numpy as np
WORK = Path(sys.argv[1]).resolve(); HELD = sys.argv[2]; ROOT = Path(__file__).resolve().parents[4]
LV = [-80, -70, -62, -54, -46, -38, -30, -22, -14, -6]; db = lambda v: 20*np.log10(np.maximum(abs(v), 1e-15))
CLI = r'''#include "buzzrig/dsp/Hm2Drive.h"
#include <fstream>
#include <string>
#include <vector>
int main(int, char** v) { std::ifstream j(v[1]); double r; buzzrig::Hm2Drive::Parameters p; std::string a, b;
  while (j >> r >> p.drive >> p.bass >> p.treble >> p.level >> a >> b) {
    std::ifstream f(a, std::ios::binary | std::ios::ate); std::vector<float> x(size_t(f.tellg()) / 4); f.seekg(0); f.read((char*)x.data(), std::streamsize(x.size() * 4));
    buzzrig::Hm2Drive d; d.setParameters(p); d.prepare(r); float* c[1] = {x.data()}; d.process(c, 1, int(x.size()));
    std::ofstream(b, std::ios::binary).write((char*)x.data(), std::streamsize(x.size() * 4)); } }'''
def load(n): sr, J, Y = pickle.load(open(WORK/f'd_{n}.pkl', 'rb')); return sr, J, [np.asarray(y, float) for y in Y]
def core(J, sr):
    D = WORK/'c'; D.mkdir(exist_ok=True); L = []; O = []
    for i, (x, k) in enumerate(J):
        np.asarray(x, '<f4').tofile(D/f'i{i}'); O.append(D/f'o{i}'); L.append(' '.join(map(str, [sr, *(k.get(q, .5) for q in ('drive', 'bass', 'treble', 'level')), D/f'i{i}', O[-1]])))
    (D/'jobs').write_text('\n'.join(L)+'\n'); subprocess.run([WORK/'cli', D/'jobs'], check=True); return [np.fromfile(o, '<f4').astype(float) for o in O]
def fr(y): z = np.zeros(1 << 16); s = y[200:][:1 << 16]; z[:len(s)] = s; return db(np.fft.rfft(z)/1e-5)
def spec(y, i, lag, sr=48000): m = sr//10; e = (i+1)*sr//4-sr//100+lag; return abs(np.fft.rfft(y[e-m:e]))/m*2
def verdict(name, v, lim, lab):
    v = np.array(v); o = int(np.argmax(v)); print(f"{name}: {'PASS' if v.max() <= lim else 'FAIL'}  max {v.max():.3f} (limit {lim}), over {int((v > lim).sum())}/{len(v)}, median {np.median(v):.3f}, worst {lab[o]}")
def detail(test, knobs, tone, level, lines, ref, core):
    if '--details' not in sys.argv[3:]:
        return
    worst = int(np.argmax(np.abs(np.subtract(core, ref))))
    print(test, knobs['drive'], tone, level, lines[worst], ref[worst], core[worst],
          abs(core[worst]-ref[worst]), sep='\t')
def nonharm(y, f, sr):
    n = sr//2; s = y[sr//4:sr//4+n]; F = abs(np.fft.rfft(s*np.hanning(len(s))))**2; h = np.zeros(len(F), bool); h[:4] = True
    for q in range(1, int(sr/2//f)+1): h[q*f//2-4:q*f//2+5] = True
    return 10*np.log10(F[~h].sum()/F[f//2-4:f//2+5].sum())
(WORK/'cli.cpp').write_text(CLI); subprocess.run(['clang++', '-std=c++20', '-O3', '-DNDEBUG', f'-I{ROOT}/src', WORK/'cli.cpp', '-o', WORK/'cli'], check=True)
f = np.fft.rfftfreq(1 << 16, 1/48000); ix = np.searchsorted(f, np.geomspace(50, 10000, 60))
def h1(name, J, Y, lim): M = core(J, 48000); verdict(name, [abs(fr(m)-fr(y))[ix].max() for m, y in zip(M, Y)], lim, [k for _, k in J])
_, J, Y = load('ir'); h1('H1 response, training', J, Y, 1.0)
_, J, Y = load('bt'); h1('H1 response, Bass x Treble training', J, Y, 1.0)
_, J, Y = load(HELD)
# The archived first capture was split across two batches. Fresh captures use one.
if HELD == 'v1' and len(J) == 20:
    _, jobs2, outputs2 = load('v2')
    J, Y = J + jobs2, Y + outputs2
if len(J) != 40 or len(Y) != 40:
    sys.exit('Expected 8 impulses, 24 stepped tones and 8 IMD sweeps')
h1('H1 response, held-out '+HELD, J[:8], Y[:8], 1.5)
M = core(J[8:32], 48000); A = [[], [], [], [], []]; lab = []; tl = []
for (x, k), y, m, fq in zip(J[8:32], Y[8:32], M, [180, 900, 2600]*8):
    for i, l in enumerate(LV):
        n = min(9, int(16000//fq)); a, b = ([spec(s, i, g)[int(round(fq*q*.1))] for q in range(1, n+1)] for s, g in ((y, 16), (m, 4))); a, b = np.array(a), np.array(b); t = [db(np.sqrt((v[1:]**2).sum())/v[0]) for v in (a, b)]
        lab.append((k, fq, l)); A[0].append(abs(db(b[0])-db(a[0]))); A[1].append(abs(b[1:]/b[0]-a[1:]/a[0]).max()); A[3].append(abs(a-b).max()/a.max())
        detail('H3', k, fq, l, np.arange(2, n+1)*fq, a[1:]/a[0], b[1:]/b[0])
        if t[0] > -40: A[2].append(abs(t[1]-t[0])); tl.append((k, fq, l))
verdict('H2 fundamental dB', A[0], 1.5, lab); verdict('H3 harmonics re fundamental', A[1], .06, lab); verdict('H4 THD dB', A[2], 3, tl); print('   diagnostic, not a criterion: component error re the strongest component, median %.3f, max %.3f' % (np.median(A[3]), max(A[3])))
V = []; lab = []
for (x, k), y, m in zip(J[32:], Y[32:], core(J[32:], 48000)):
    for i, (a, b, l) in enumerate((a, b, l) for a, b in ((110, 170), (440, 560), (1000, 1300), (3000, 3700)) for l in (-60, -40, -20)):
        p, q = spec(y, i, 16), spec(m, i, 4); g = lambda s, z: s[int(round(z*.1))]; n, r = (max(g(s, a), g(s, b)) for s in (p, q)); V.append(max(abs(g(q, z)/r-g(p, z)/n) for z in (b-a, a+b, 2*a-b, 2*b-a))); lab.append((k, a, b, l))
        lines = (b-a, a+b, 2*a-b, 2*b-a)
        detail('H5', k, f'{a}+{b}', l, lines, [g(p,z)/n for z in lines], [g(q,z)/r for z in lines])
verdict('H5 intermodulation', V, .06, lab)
_, Jx, Yx = load('x'); print('repeats, max difference', [float(abs(Yx[b]-Yx[b+i]).max()) for b in (0, 5) for i in range(1, 5)])
for r in (44100, 48000, 96000):
    x = 10**(-12/20)*np.sin(2*np.pi*7310*np.arange(r)/r); v = nonharm(core([(x, {})], r)[0], 7310, r); print(f"H6 aliasing {r}: {'PASS' if v <= -40 else 'FAIL'} {v:.1f} dBc", '(reference %.1f)' % nonharm(Yx[-1], 7310, 48000) if r == 48000 else '')
for (x, k), y, m in zip(Jx[10:12], Yx[10:12], core(Jx[10:12], 48000)): y = y[16:]; m = m[4:4+len(y)]; a, b = db(m.std())-db(y[:len(m)].std()), db(m.max() if m.max() > -m.min() else m.min())-db(abs(y).max()); print(f"H7 DI {k}: {'PASS' if abs(a) <= 1.5 and abs(b) <= 2.5 else 'FAIL'} RMS {a:+.2f} peak {b:+.2f} dB")
B = {r: [np.interp(np.geomspace(50, 8000, 80), np.fft.rfftfreq(1 << 16, 1/r), fr(m)) for m in core([(np.eye(1, r, 200)[0]*1e-5, k) for k in (dict(drive=0), {}, dict(drive=1), dict(bass=1), dict(treble=1))], r)] for r in (48000, 44100, 96000)}
v = max(abs(a-b).max() for r in (44100, 96000) for a, b in zip(B[r], B[48000])); print(f"H8 44.1/96 vs 48 kHz: {'PASS' if v <= .5 else 'FAIL'} {v:.2f} dB")
