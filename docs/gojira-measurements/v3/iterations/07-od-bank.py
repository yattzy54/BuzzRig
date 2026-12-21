#!/usr/bin/env python3
"""07-od-tone bank fit (stdlib only). Usage: python3 -I 07-od-bank.py BASE_CURVES.json [train|all]
Replaces the OD post low-pass by a bank of fixed-frequency RBJ filters (4 peaks Q 1.0 + high shelf) whose dB gains and an overall gain are
fitted per Tone knot against N_t = ref_t - P (see 07-od-fit.py). The cascade is exact in dB, so per knot it is a small nonlinear LS
(Gauss-Newton on the true digital responses). Knots: train positions (0/.25/.5/.75/1) -> law; hold-out (.125/.375/.625/.875) scored by interpolation."""
import json, math, sys
exec(open('07-od-fit.py').read().split("def model")[0].replace("c = json.load(open(sys.argv[1]))", "c = json.load(open(sys.argv[1]))"))
SR = 48000.0
BANDS = [('pk', 150, 1.0), ('pk', 400, 1.0), ('pk', 1000, 1.0), ('pk', 2400, 1.0), ('pk', 5500, 1.0)]  # + 1st-order LP, corner fitted (last gain slot = ln fc)
def coef(kind, fr, q, g):
    A = 10 ** (g / 40); w0 = 2 * math.pi * fr / SR; cw, sw = math.cos(w0), math.sin(w0); al = sw / (2 * q)
    if kind == 'pk':
        a0 = 1 + al / A; return [(1 + al * A) / a0, -2 * cw / a0, (1 - al * A) / a0, -2 * cw / a0, (1 - al / A) / a0]
    sA = 2 * math.sqrt(A) * al; a0 = (A + 1) - (A - 1) * cw + sA
    return [A * ((A + 1) + (A - 1) * cw + sA) / a0, -2 * A * ((A - 1) + (A + 1) * cw) / a0, A * ((A + 1) + (A - 1) * cw - sA) / a0,
            2 * ((A - 1) - (A + 1) * cw) / a0, ((A + 1) - (A - 1) * cw - sA) / a0]
def mag_db(cf, f):
    z = complex(math.cos(2 * math.pi * f / SR), -math.sin(2 * math.pi * f / SR))
    return 20 * math.log10(abs((cf[0] + cf[1] * z + cf[2] * z * z) / (1 + cf[3] * z + cf[4] * z * z)))
def resp(gains, off):
    cfs = [coef(k, fr, q, g) for (k, fr, q), g in zip(BANDS, gains[:-1])]
    fc = math.exp(gains[-1])
    g = math.tan(math.pi * fc / SR); k = g / (1 + g); p = (1 - g) / (1 + g)   # bilinear 1st-order low-pass (TPT), as in the C++ filter
    def lp(f):
        z = complex(math.cos(2 * math.pi * f / SR), -math.sin(2 * math.pi * f / SR)); return 20 * math.log10(abs(k * (1 + z) / (1 - p * z)))
    return [off + lp(f) + sum(mag_db(cf, f) for cf in cfs) for f in F]
def solve(A, b):
    n = len(b); M = [r[:] + [b[i]] for i, r in enumerate(A)]
    for i in range(n):
        p = max(range(i, n), key=lambda r: abs(M[r][i])); M[i], M[p] = M[p], M[i]
        for r in range(n):
            if r != i:
                m = M[r][i] / M[i][i]; M[r] = [a - m * b2 for a, b2 in zip(M[r], M[i])]
    return [M[i][n] / M[i][i] for i in range(n)]
def fit_knot(y):
    x = [0.0] * len(BANDS) + [math.log(3000.0), sum(y) / len(y)]
    for _ in range(8):
        r = [yi - mi for yi, mi in zip(y, resp(x[:-1], x[-1]))]; J = []
        for j in range(len(x)):
            xp = x[:]; xp[j] += 0.05; rp = resp(xp[:-1], xp[-1]); base = resp(x[:-1], x[-1])
            J.append([(a - b) / 0.05 for a, b in zip(rp, base)])
        A = [[sum(J[i][k] * J[j][k] for k in range(len(F))) + (1e-3 if i == j else 0) for j in range(len(x))] for i in range(len(x))]
        bb = [sum(J[i][k] * r[k] for k in range(len(F))) for i in range(len(x))]
        dx = solve(A, bb); x = [a + b for a, b in zip(x, dx)]
    return x
def rms_off(x, y):
    d = [p - q for p, q in zip(x, y)]; o = sorted(d)[len(d) // 2]; return math.sqrt(sum((v - o) ** 2 for v in d) / len(d))
def rms_abs(x, y): return math.sqrt(sum((p - q) ** 2 for p, q in zip(x, y)) / len(x))
knots = {}
for t in T:
    knots[t] = fit_knot(tgt[t])
    print('t %-5g gains %s off %+.2f  rms %.3f (abs %.3f)' % (t, ' '.join('%+.2f' % g for g in knots[t][:-2]) + ' fc %.0f' % math.exp(knots[t][-2]), knots[t][-1], rms_off(resp(knots[t][:-1], knots[t][-1]), tgt[t]), rms_abs(resp(knots[t][:-1], knots[t][-1]), tgt[t])))
def interp(tbl_ts, t):
    ts = sorted(tbl_ts)
    for a, b in zip(ts, ts[1:]):
        if a <= t <= b:
            W = lambda x: x ** 1.5 / (x ** 1.5 + (1 - x) ** 1.5) if 0 < x < 1 else float(x); u = (W(t) - W(a)) / (W(b) - W(a)); return [(1 - u) * p + u * q for p, q in zip(knots[a], knots[b])]
print('--- law from train knots, linear in t; hold-out scores (offset removed / absolute dB)')
TR = [0, .25, .5, .75, 1]
for t in HOLD:
    x = interp(TR, t); y = resp(x[:-1], x[-1]); print('hold %-6g rms %.3f abs %.3f' % (t, rms_off(y, tgt[t]), rms_abs(y, tgt[t])))
print('--- C++ table: t, gains(150,400,1000,2400,5500 dB), fc Hz, off dB')
for t in T: print('    {%g, {%s}, %.1f, %.3f},' % (t, ', '.join('%.3f' % g for g in knots[t][:-2]), math.exp(knots[t][-2]), knots[t][-1]))
json.dump({'bands': BANDS, 'knots': {str(t): knots[t] for t in T}}, open(sys.argv[1] + '.bank.json', 'w'))
