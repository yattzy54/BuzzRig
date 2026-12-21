#!/usr/bin/env python3
"""07-od-small-signal · single-tone steady-state model of the OD pedal (stdlib only).
Chain as in BuzzRigEffects.cpp OverdrivePedal::process (new law): HPF1 380 Hz -> driveLf HPF1 27*(1-d)^5 -> peak 740 Hz Q .9 +2 dB -> clipper ->
7 Hz DC block; + 0.22 * dry; -> Tone (5 peaks + LP1 + gain, Tone 0.5 knot) -> Level 5 (x1). Single tone => memoryless clipper fundamental.
Used to screen clipper shapes against the Gojira X S4 captures; the real renders (07-odss-eval.py) decide."""
import cmath, math, json, sys

FS = 48000.0
def zf(f): return cmath.exp(-1j * 2 * math.pi * f / FS)
def hpf1(f, fc):
    K = math.tan(math.pi * fc / FS); z = zf(f); a = (1 - K) / (1 + K)
    return (1 / (1 + K)) * (1 - z) / (1 - a * z)
def lpf1(f, fc):
    K = math.tan(math.pi * fc / FS); z = zf(f)
    return (K / (1 + K)) * (1 + z) / (1 - ((1 - K) / (1 + K)) * z)
def peak(f, f0, q, g):
    A = 10 ** (g / 40); w0 = 2 * math.pi * f0 / FS; al = math.sin(w0) / (2 * q); c = math.cos(w0)
    b = [1 + al * A, -2 * c, 1 - al * A]; a = [1 + al / A, -2 * c, 1 - al / A]; z = zf(f)
    return (b[0] + b[1] * z + b[2] * z * z) / (a[0] + a[1] * z + a[2] * z * z)
BANDS = [150, 400, 1000, 2400, 5500]
KNOTS11 = [(0.0, [1.772, 0.758, -1.924, -2.578, -1.584], 826.4, -0.108), (0.0625, [1.816, 0.612, -3.081, -4.376, -2.133], 1458.6, -0.156),
           (0.125, [1.821, 0.677, -2.600, -3.383, -1.493], 1653.9, -0.158), (0.25, [1.793, 1.003, -1.120, -1.581, -0.950], 1732.0, -0.114),
           (0.375, [1.773, 1.515, 0.252, -0.516, -0.797], 1749.9, -0.058), (0.5, [1.767, 2.100, 1.468, 0.289, -0.690], 1759.3, -0.001),
           (0.625, [1.761, 2.683, 2.640, 1.131, -0.514], 1772.9, 0.056), (0.75, [1.736, 3.198, 3.858, 2.260, -0.127], 1811.4, 0.115),
           (0.875, [1.680, 3.542, 5.048, 3.859, 0.830], 1996.4, 0.178), (0.9375, [1.633, 3.609, 5.448, 4.477, 1.561], 2431.8, 0.218),
           (1.0, [1.587, 3.596, 5.702, 4.181, 1.163], 4845.0, 0.256)]
def tone_law(t):
    t = min(max(t, 0.0), 1.0); k = 0
    while k + 2 < len(KNOTS11) and t > KNOTS11[k + 1][0]: k += 1
    a, b = KNOTS11[k], KNOTS11[k + 1]; u = (t - a[0]) / (b[0] - a[0])
    g = [x + u * (y - x) for x, y in zip(a[1], b[1])]
    return g, math.exp(math.log(a[2]) + u * (math.log(b[2]) - math.log(a[2]))), a[3] + u * (b[3] - a[3])
def tone(f, t=0.5):
    g, lp, off = tone_law(t); h = 1
    for fb, gb in zip(BANDS, g): h *= peak(f, fb, 1.0, gb)
    return h * lpf1(f, lp) * 10 ** (off / 20)

DRV_K, DRV_P, CEIL, DRY, BIAS = 20.7, 0.836, 0.032, 0.22, 0.08
def pre(f, d):
    fl = max(0.5, 27.0 * (1 - d) ** 5)
    return hpf1(f, 380.0) * hpf1(f, fl) * peak(f, 740.0, 0.9, 2.0)

N = 256
TH = [2 * math.pi * (i + 0.5) / N for i in range(N)]
SIN = [math.sin(t) for t in TH]
def fund(fn, a):
    """in-phase fundamental of fn(a sin th) (odd part; bias handled inside fn)."""
    return sum(fn(a * s) * s for s in SIN) * 2.0 / N

def tanh_clip(g):
    b = math.tanh(BIAS)
    return lambda x: CEIL * (math.tanh(x * g / CEIL + BIAS) - b)

def out_gain_db(f, A, d, clip_fn, t=0.5):
    """fundamental output amplitude / A (dB) for our chain with clipper factory clip_fn(d) -> function of pre-clip amplitude"""
    P = pre(f, d) * A
    w = fund(clip_fn(d), abs(P)) * P / abs(P) if abs(P) > 0 else 0
    w = w * hpf1(f, 7.0)
    tot = (w + DRY * A) * tone(f, t)
    return 20 * math.log10(abs(tot) / A)

def tanh_factory(d):
    return tanh_clip(1.0 + DRV_K * d ** DRV_P)

if __name__ == '__main__':
    # check against our renders: python3 -I model.py base.json  (07-odss-eval --dump)
    curves = json.load(open(sys.argv[1]))
    import re
    for n, v in curves.items():
        m = re.match(r'd([\d.]+)(t([01]))?_-(\d+)', n)
        if not m: continue
        d = float(m.group(1)); t = float(m.group(3)) if m.group(3) else 0.5; L = int(m.group(4))
        A = 10 ** (-L / 20)
        err = []
        for k, o in v['ours'].items():
            f = 65 * 2 ** (int(k) / 6)
            err.append(out_gain_db(f, A, d, tanh_factory, t) - o)
        off = sorted(err)[len(err) // 2]
        rms = math.sqrt(sum((e - off) ** 2 for e in err) / len(err))
        print(f'{n}\tmodel-ours median {off:+.2f}\trms {rms:.2f}\tmax {max(abs(e) for e in err):.2f}')
