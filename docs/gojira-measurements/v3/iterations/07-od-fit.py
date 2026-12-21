#!/usr/bin/env python3
"""07-od-tone fit (stdlib only). Usage: python3 -I 07-od-fit.py BASE_CURVES.json   (json from 07-od-eval.py --dump on the baseline)
Target N_t(f) = ref_t(f) - P(f), where P = our pre-tone response (baseline Tone 10 with its 7.8 kHz 2nd-order low-pass divided out; at Drive 5/10 the
clipper is saturated, so the fundamental is set by the pre-clip filters and the dry blend, not by the post filter). Models fitted on the 5 train positions,
scored on the 4 hold-out ones. Complex mix model: N = G (1-w) L + w H, L = 1/(1+jf/fL), H = (jf/fH)/(1+jf/fH), post pole(s) fP, w = t^a/(t^a+(1-t)^a)."""
import cmath, json, math, random, sys
c = json.load(open(sys.argv[1]))
ks = sorted(int(k) for k in c['tone0']['ref']); F = [65 * 2 ** (b / 6) for b in ks]
def lp7800(f, fc=7800.0, q=0.7071, sr=48000.0):
    w0 = 2 * math.pi * fc / sr; al = math.sin(w0) / (2 * q); cs = math.cos(w0)
    b = [(1 - cs) / 2, 1 - cs, (1 - cs) / 2]; a = [1 + al, -2 * cs, 1 - al]
    z = cmath.exp(-1j * 2 * math.pi * f / sr)
    return abs((b[0] + b[1] * z + b[2] * z * z) / (a[0] + a[1] * z + a[2] * z * z))
P = [c['tone1']['ours'][str(b)] - 20 * math.log10(lp7800(f)) for b, f in zip(ks, F)]
T = [0, .0625, .125, .25, .375, .5, .625, .75, .875, .9375, 1]   # 07-od-tone: 1/16 end knots added after the first validation set failed at the pot ends
TRAIN = [0, .25, .5, .75, 1]; HOLD = [.125, .375, .625, .875]
tgt = {t: [c[f'tone{t:g}']['ref'][str(b)] - p for b, p in zip(ks, P)] for t in T}
VAR = int(sys.argv[2]) if len(sys.argv) > 2 else 1
def model(par, t):
    gdb, fl, fh, fp, a, c, fq = par
    w = t ** a / (t ** a + (1 - t) ** a) if 0 < t < 1 else float(t)
    out = []
    for f in F:
        L = 1 / (1 + 1j * f / fl); H = (1j * f / fh) / (1 + 1j * f / fh)
        if VAR >= 1: H = H + c
        if VAR >= 2: L = L / (1 + 1j * f / fq)
        pp = abs(1 + 1j * f / fp) * (abs(1 + 1j * f / fq) if VAR == 3 else 1)
        n = abs((1 - w) * L + w * H) / pp
        out.append(gdb + 20 * math.log10(max(n, 1e-9)))
    return out
def rms_off(x, y):  # offset removed, as in the harness
    d = [p - q for p, q in zip(x, y)]; o = sorted(d)[len(d) // 2]
    return math.sqrt(sum((v - o) ** 2 for v in d) / len(d))
def cost(par, ts):
    if min(par[1:4]) < 20 or max(par[1:4]) > 5e5 or not 0.5 < par[4] < 4 or not -3 < par[5] < 3 or not 20 < par[6] < 5e5: return 1e9
    return sum(rms_off(model(par, t), tgt[t]) ** 2 for t in ts)
def nm(f, x0, steps, it=4000):
    n = len(x0); pts = [x0[:]] + [[x0[j] + (steps[j] if j == i else 0) for j in range(n)] for i in range(n)]
    vals = [f(p) for p in pts]
    for _ in range(it):
        o = sorted(range(n + 1), key=lambda i: vals[i]); pts = [pts[i] for i in o]; vals = [vals[i] for i in o]
        cen = [sum(p[j] for p in pts[:-1]) / n for j in range(n)]
        r = [cen[j] + (cen[j] - pts[-1][j]) for j in range(n)]; fr = f(r)
        if fr < vals[0]:
            e = [cen[j] + 2 * (cen[j] - pts[-1][j]) for j in range(n)]; fe = f(e)
            pts[-1], vals[-1] = (e, fe) if fe < fr else (r, fr)
        elif fr < vals[-2]: pts[-1], vals[-1] = r, fr
        else:
            k = [cen[j] + 0.5 * (pts[-1][j] - cen[j]) for j in range(n)]; fk = f(k)
            if fk < vals[-1]: pts[-1], vals[-1] = k, fk
            else:
                for i in range(1, n + 1):
                    pts[i] = [pts[0][j] + 0.5 * (pts[i][j] - pts[0][j]) for j in range(n)]; vals[i] = f(pts[i])
    i = min(range(n + 1), key=lambda i: vals[i]); return pts[i], vals[i]
best = None; random.seed(1)
for _ in range(30):
    x0 = [random.uniform(-6, 6), random.uniform(150, 1500), random.uniform(500, 6000), random.uniform(3000, 30000), 1.5, random.uniform(0, 1), random.uniform(500, 20000)]
    p, v = nm(lambda q: cost(q, TRAIN), x0, [2, 100, 400, 2000, .2, .3, 1000])
    if best is None or v < best[1]: best = (p, v)
par = best[0]
print('VAR',VAR,'params gdB %.2f fL %.0f fH %.0f fP %.0f a %.3f c %.3f fQ %.0f' % tuple(par))
for t in T:
    print('%-6g %s rms %.3f dB' % (t, 'train' if t in TRAIN else 'hold ', rms_off(model(par, t), tgt[t])))
print('P(f) pre-tone response dB:', ' '.join('%.0f:%+.1f' % (f, p) for f, p in zip(F[::4], P[::4])))
json.dump({'par': par, 'P': P, 'F': F}, open(sys.argv[1] + '.fit.json', 'w'))
