# 00d-tc09 tail: validation of the two estimators of 00d-tc09-tail.py on synthetic signals with known answers.
# usage: uv run --with numpy --with scipy python 00d-tc09-tail-synth.py
import importlib.util, math
from pathlib import Path
import numpy as np

spec = importlib.util.spec_from_file_location('tail', Path(__file__).with_name('00d-tc09-tail.py'))
t = importlib.util.module_from_spec(spec); spec.loader.exec_module(t)
SR = t.SR
rng = np.random.default_rng(7)


def note(n, start, f0, tau, amp, only=None, env_extra=None, ph0=0.3):
    x = np.zeros(n); m = n - start; tt = np.arange(m) / SR
    for k in (only or range(1, 9)):
        e = np.exp(-tt / (tau / (1 + .15 * (k - 1)))) * np.minimum(1, tt / .004)
        if env_extra is not None and k == 1:
            e = e * env_extra[:m]
        x[start:] += amp / k * e * np.sin(2 * np.pi * f0 * k * tt + ph0 * k)
    return x


def stat(v):
    a = sorted(abs(x) for x in v)
    return f'N={len(a):3d} median {np.median(a):6.2f} p95 {a[max(0, math.ceil(.95 * len(a)) - 1)]:6.2f} max {a[-1]:6.2f} signed med {np.median(v):+6.2f}'


# (a) known F0 change: extra decay of the fundamental only, truth = windowed envelope ratio
res = {}
n = int(3 * SR); s = int(.2 * SR); tt = np.arange(n - s) / SR
for f0 in (41.2, 46.25, 55.0, 65.4, 82.4):
    for tau in (.4, .8, 1.6):
        for extra in ('const-1', 'const-20', 'tau0.5', 'tau2'):
            g = (10 ** (-float(extra[6:]) / 20) * np.ones(n - s)) if extra.startswith('const') else np.exp(-tt / float(extra[3:]))
            for cond in ('clean', 'noise-55', 'tail+fourth', 'tail+semitone', 'f0+1%', 'window0.4s'):
                a, b = s + int(.3 * SR), s + int((.7 if cond == 'window0.4s' else 1.8) * SR)
                add = np.zeros(n)
                if cond == 'noise-55':
                    add = rng.normal(0, 10 ** (-55 / 20), n)
                if cond.startswith('tail'):
                    add = note(n, 0, f0 * (1.3348 if 'fourth' in cond else 1.0595), 1.0, .1)
                dry = note(n, s, f0, tau, .2) + add
                wet = note(n, s, f0, tau, .2, env_extra=g) + add
                fe = f0 * (1.01 if cond == 'f0+1%' else 1)
                est = t.f0_level(wet, fe, a, b) - t.f0_level(dry, fe, a, b)
                w = 0.5 - 0.5 * np.cos(2 * np.pi * (np.arange(b - a) + .5) / (b - a))
                e0 = np.exp(-tt[a - s:b - s] / tau)
                truth = 20 * math.log10(np.sum(w * e0 * g[a - s:b - s]) / np.sum(w * e0))
                if truth > -40:
                    res.setdefault(cond, []).append(est - truth)
print('(a) F0 change estimate - truth, dB')
for k, v in res.items():
    print(f'  {k:14s} {stat(v)}')
per = []
for f0 in (41.2, 55.0, 82.4, 110.0, 196.0, 247.0):
    for noise in (-90, -45):
        x = note(int(2 * SR), 4800, f0, .8, .2) + rng.normal(0, 10 ** (noise / 20), int(2 * SR))
        f, p = t.estimate_f0(x, int(.4 * SR), int(1.5 * SR))
        per.append(100 * (f / f0 - 1))
print('  f0 estimator error, %:', stat(per))

# (b) known G(t): instant fall (1.5 ms), release linear in dB over R s
for model in ('thall', 'legacy', 'adv'):
    err, merr, st, mst, depth = {}, {}, {}, {}, {}
    depths = (-12,) if model == 'adv' else (-12, -40, -80)
    for f0 in (41.2, 55.0, 82.4):
        for D in depths:
            for R in (.04, .1, .26, .6):
                for cond in ('clean', 'noise-60', 'overlap'):
                    n = int(1.6 * SR); s = int(.2 * SR); end = n
                    x = note(n, s, f0, .8, .2)
                    if cond == 'noise-60':
                        x = x + rng.normal(0, 1e-3, n)
                    if cond == 'overlap':
                        x = x + note(n, 0, f0 * 1.4983, 1.2, .08) + note(n, s + int(.15 * SR), f0 * 1.335, .8, .15)
                    tm = (np.arange(n) - s) / SR
                    gdb = np.where(tm < 0, 0.0, np.where(tm < .0015, D * tm / .0015, np.minimum(0, D * (1 - (tm - .0015) / R))))
                    G = 10 ** (gdb / 20)
                    if model == 'adv':
                        y = x - (1 - G) * t.bp145(x)
                    else:
                        lp, hp = t.lp2_hp2(t.legacy_u(x, 100) if model == 'legacy' else x)
                        y = G * lp - hp
                    y = (y + rng.normal(0, 3e-5, n)).astype(np.float32).astype(float)
                    truth = 1.5 + R * (1 + 1 / D) * 1000
                    g, v = t.gain_trace(model, y, x, 100)
                    status, t1, mn = t.recovery(g, v, s, end)
                    st[status] = st.get(status, 0) + 1
                    if status == 'ok':
                        err.setdefault(cond, []).append(t1 - truth)
                        depth.setdefault(D, []).append(mn - D)
                    ms, mt = t.model_free(t.sub_band(y), t.sub_band(x), s, end)
                    mst[ms] = mst.get(ms, 0) + 1
                    if ms == 'ok':
                        merr.setdefault(cond, []).append(mt - truth)
    print(f'(b) {model}: T1 estimate - truth, ms; gain method statuses {st}')
    for k, v in err.items():
        print(f'  gain  {k:9s} {stat(v)}')
    for D, v in depth.items():
        print(f'  min G error at true {D} dB: median {np.median(v):+.1f} dB')
    print(f'  cross-check statuses {mst}')
    for k, v in merr.items():
        print(f'  20-120 Hz {k:9s} {stat(v)}')
