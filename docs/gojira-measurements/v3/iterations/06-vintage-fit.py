#!/usr/bin/env python3
"""06-vintage · identification of the Vintage Fuzz structure from Rabea X Vintage data (stage 'fit' of the iteration).

  uv run --offline --with numpy --with scipy python3 docs/gojira-measurements/v3/iterations/06-vintage-fit.py [--modern] center|fuzz|bass|treble

Model (all at 4x = 192 kHz, no aliasing): asymmetric input stage -> pre HP2 -> gain -> y = knee_asym(u + bias + beta*env(|u|) + kappa*u^2/(1+(u/s)^2))
-> low shelf (fixed) -> LP1 -> Bass shelf -> Treble sections. `center` fits the clipper and the fixed post filters
with Fuzz/Bass/Treble at 50 %, `fuzz` the per-anchor gain/HP corner/Q, `bass` the shelf pair, `treble` the
four-section correction. Data: 06-vintage-ref.csv (sweep), 00e-vintage-metrics.csv / -linear.csv (200 Hz level series).
The constants printed here are the ones compiled into src/buzzrig/dsp/FuzzVintage.h.
"""
import csv, math, sys
from pathlib import Path
import numpy as np
from scipy.optimize import least_squares
from scipy.signal import lfilter

HERE = Path(__file__).parent
MODERN = '--modern' in sys.argv   # fit Modern data (06-modern-ref.csv, 00e-modern-*.csv); constants then go to the Modern set in FuzzVintage.h
if MODERN: sys.argv.remove('--modern')
TAG = 'modern' if MODERN else 'vintage'
LV = -84   # level of the sweep used for the Bass/Treble fits; --level=-12 fits the clipped state (Modern: the tone controls are far deeper there than at small signal)
for _a in list(sys.argv):
    if _a.startswith('--level='): LV = int(_a[8:]); sys.argv.remove(_a)
SR, OS = 48000, 4
FS = SR*OS
KA, KW = 0.65032198, 0.34270960


def bq_hp(f, q):
    w = 2*math.pi*f/FS; c, s = math.cos(w), math.sin(w); a = s/(2*q)
    b = np.array([(1+c)/2, -(1+c), (1+c)/2]); A = np.array([1+a, -2*c, 1-a]); return b/A[0], A/A[0]
def lp1(f):
    k = math.tan(math.pi*f/FS); g = k/(1+k); return np.array([g, g]), np.array([1, -(1-2*g)])
def shelf1(zero_hz, pole_hz):
    kz, kp = math.tan(math.pi*zero_hz/FS), math.tan(math.pi*pole_hz/FS)
    return np.array([1+kz, kz-1])/(1+kp), np.array([1, (kp-1)/(1+kp)])
def knee(v):
    m = np.abs(v); t = m-KA
    y = np.where(m <= KA, m, np.where(t <= 2*KW, m-t*t/(4*KW), KA+KW)); return np.sign(v)*y
def clip(u, ap, an):
    return np.where(u >= 0, ap*knee(u/ap), an*knee(u/an))
def rbj(kind, f, q, g):
    A = 10**(g/40); w = 2*math.pi*f/FS; c = math.cos(w); al = math.sin(w)/(2*q); r = 2*math.sqrt(A)*al
    if kind == 'p': b = [1+al*A, -2*c, 1-al*A]; a = [1+al/A, -2*c, 1-al/A]
    if kind == 'l': b = [A*((A+1)-(A-1)*c+r), 2*A*((A-1)-(A+1)*c), A*((A+1)-(A-1)*c-r)]; a = [(A+1)+(A-1)*c+r, -2*((A-1)+(A+1)*c), (A+1)+(A-1)*c-r]
    if kind == 'h': b = [A*((A+1)+(A-1)*c+r), -2*A*((A-1)+(A+1)*c), A*((A+1)+(A-1)*c-r)]; a = [(A+1)-(A-1)*c+r, 2*((A-1)-(A+1)*c), (A+1)-(A-1)*c-r]
    return np.array(b)/a[0], np.array(a)/a[0]
def tone(f, level):
    t = np.arange(round(0.2*FS))/FS; return np.sin(2*np.pi*f*t)*10**(level/20)
def sine_fit(y, f, nh=5):
    t = np.arange(len(y))/FS
    cols = [np.ones_like(t)]
    for k in range(1, nh+1): cols += [np.sin(2*np.pi*k*f*t), np.cos(2*np.pi*k*f*t)]
    a = np.linalg.lstsq(np.stack(cols, 1), y, rcond=None)[0]
    return [float(np.hypot(a[1+2*i], a[2+2*i])) for i in range(nh)]
def measure(y, f):
    seg = y[round(.1*FS):round(.2*FS)]; amps = sine_fit(seg, f); ac = seg-seg.mean()
    return amps, float(np.sqrt(np.mean(ac**2)))

# center parameter vector
NAMES = ['hp_f', 'hp_q', 'gain_db', 'clip_pos', 'neg_ratio', 'lp_f', 'ls_f', 'ls_db', 'out_db', 'bias', 'beta', 'env_f', 'kappa', 's', 'in_pos', 'in_ratio', 'lp2_f']   # lp2_f (Modern only): second post low-pass pole, optional 17th entry
def chain(x, th, post=True):
    hp_f, hp_q, g, ap, ratio, lp_f, ls_f, ls_db, og, bias, beta, env_f, kappa, s, cin, rin = th[:16]
    x = clip(x, cin, cin*rin)   # input stage: asymmetric, first to saturate on loud DI peaks
    u = lfilter(*bq_hp(hp_f, hp_q), x)*10**(g/20)
    env = lfilter(*lp1(env_f), np.abs(u))
    arg = u+bias*ap+beta*env+kappa*u*u/(1+(u/s)**2)
    y = clip(arg, ap, ap*ratio)
    if post:
        y = lfilter(*shelf1(ls_f*10**(ls_db/20), ls_f), y); y = lfilter(*lp1(lp_f), y)
        if len(th) > 16: y = lfilter(*lp1(th[16]), y)
    return y*10**(og/20)

def load():
    ref = list(csv.DictReader(open(HERE/f'06-{TAG}-ref.csv')))
    def R(case, level): return {int(r['f']): r for r in ref if r['case'] == case and r['level'] == str(level) and not r['f'].startswith('long')}
    e00 = [r for r in csv.DictReader(open(HERE/f'00e-{TAG}-metrics.csv')) if r['sr'] == '48000']
    lin = [r for r in csv.DictReader(open(HERE/f'00e-{TAG}-linear.csv')) if r['sr'] == '48000' and r['case'] == 'center']
    return R, e00, lin
def db(x): return 20*np.log10(max(x, 1e-12))
def fl(v): return max(float(v), -70) if v not in ('', None) else None

def center_residuals(th, R, e00, lin, hw=0.3):
    res = []
    for lv in (-84, -36, -12):
        rr = R('center', lv)
        for f in sorted(rr):
            amps, _ = measure(chain(tone(f, lv), th), f)
            res.append(db(amps[0])-lv-float(rr[f]['gain_db']))
            if lv > -84:
                for k in (1, 2):
                    ref = fl(rr[f].get(f'h{k+1}_dbc'))
                    if ref is not None: res.append(hw*(max(db(amps[k]/amps[0]), -70)-ref))
    for src in (e00, lin):
        for r0 in src:
            if r0['case'] != 'center' or not r0['segment'].startswith('200_'): continue
            lv = float(r0['segment'][4:]); amps, rms = measure(chain(tone(200, lv), th), 200)
            res.append(db(rms)-float(r0['output_rms_db']))
            for k, key in ((1, 'h2_dbc'), (2, 'h3_dbc')): res.append(hw*(max(db(amps[k]/amps[0]), -70)-fl(r0[key])))
    return np.array(res)

TH0 = np.array([86.85, 0.3097, 49.58, 0.1635, 1.438, 3105.6, 399.97, 1.348, -12.09, -0.4005, 0.303, 4.36, 0.379, 0.116, 0.3515, 0.6236])
LO = np.array([30, .3, 10, .02, .2, 500, 40, -3, -40, -1, -2, 1, 0, 0.01, 0.05, 0.2]); HI = np.array([600, 2, 80, 2, 2.0, 12000, 800, 6, 10, 1, 2, 200, 2, 1, 3, 2])

def main():
    what = sys.argv[1] if len(sys.argv) > 1 else 'center'
    R, e00, lin = load()
    if what == 'center':
        starts = [TH0]
        if MODERN:   # no prior for Modern: several starts around a symmetric-clipper guess, keep the best
            rng = np.random.default_rng(11); g = np.array([80, 0.5, 30, 0.2, 1.05, 4000, 400, 0.5, -10, -0.05, 0.05, 4.4, 0.1, 0.116, 1.0, 1.0])
            starts = [np.clip(g*np.exp(rng.normal(0, 0.25, len(g)))*np.where(g < 0, 1, 1), LO+1e-6, HI-1e-6) for _ in range(8)]
        sols = [least_squares(center_residuals, t0, bounds=(LO, HI), args=(R, e00, lin), diff_step=1e-3, max_nfev=80, verbose=0) for t0 in starts]
        for q in sols: print('start cost', round(float(q.cost), 3), flush=True)
        sol = min(sols, key=lambda q: q.cost)
        print(dict(zip(NAMES, np.round(sol.x, 5)))); print('rms', np.sqrt(np.mean(sol.fun**2)), 'max', np.max(abs(sol.fun)))
        np.save(sys.argv[2], sol.x)  # e.g. a scratch path

def fit_fuzz(thc, R, e00):
    out = {}
    for case, dg in ((('fuzz0', -45), ('fuzz25', -6), ('fuzz75', 4), ('fuzz100', 6)) if MODERN else (('fuzz0', -6), ('fuzz25', -4), ('fuzz75', 6), ('fuzz100', 20))):
        rows = {lv: R(case, lv) for lv in (-84, -36, -12)}
        extra = [r for r in e00 if r['case'] == case and r['segment'] in ('200_-60', '200_-48', '200_-18')]
        fixed_hp = MODERN and case != 'fuzz0'   # Modern: the small-signal LF roll-off is the same for Fuzz >= 25 % (data), only the gain moves
        def res(q):
            th = thc.copy()
            if fixed_hp: th[2] = q[0]
            else: th[2], th[0], th[1] = q
            o = []
            for lv in (-84, -36, -12):
                for f in sorted(rows[lv]):
                    amps, _ = measure(chain(tone(f, lv), th), f); o.append(db(amps[0])-lv-float(rows[lv][f]['gain_db']))
            for r0 in extra:
                lv = float(r0['segment'][4:]); _, rms = measure(chain(tone(200, lv), th), 200); o.append(db(rms)-float(r0['output_rms_db']))
            return np.array(o)
        if fixed_hp:
            s = least_squares(res, [thc[2]+dg], bounds=([-40], [110]), diff_step=1e-3, max_nfev=60)
            print(case, 'gain_db =', np.round(s.x, 4), '(HP fixed at centre)', 'rms', round(float(np.sqrt(np.mean(s.fun**2))), 2), 'max', round(float(np.max(abs(s.fun))), 2), flush=True)
            out[case] = np.array([s.x[0], thc[0], thc[1]]); continue
        s = least_squares(res, [thc[2]+dg, thc[0], thc[1]], bounds=([-40, 3 if MODERN else 30, .1 if MODERN else .2], [110, 600, 2]), diff_step=1e-3, max_nfev=60)
        print(case, 'gain_db,hp_f,hp_q =', np.round(s.x, 4), 'rms', round(float(np.sqrt(np.mean(s.fun**2))), 2), 'max', round(float(np.max(abs(s.fun))), 2), flush=True)
        out[case] = s.x
    return out

def fit_bass(R):
    F = np.array(sorted(R('center', LV)), float)
    for case in ('bass0', 'bass100'):
        y = np.array([float(R(case, LV)[int(f)]['gain_db'])-float(R('center', LV)[int(f)]['gain_db']) for f in F])
        def model(q):
            sv = 1j*F/q[0]; G = 10**(q[1]/20); return 20*np.log10(abs((sv+G)/(sv+1)))
        s = least_squares(lambda q: model(q)-y, [150, 10*np.sign(y[0])], bounds=([20, -40], [1000, 40]))
        print(case, 'pole/zero shelf fc, G(dB) =', np.round(s.x, 2), 'rms', round(float(np.sqrt(np.mean(s.fun**2))), 3))
    print('=> zero/pole pair (37.3, 352.2) Hz swaps between Bass 0 and 100; centre', round(math.sqrt(37.27*352.17), 2), 'Hz, ratio', round(math.sqrt(352.17/37.27), 4))

def fit_treble(R):
    F = np.array(sorted(R('center', LV)), float)
    Fs = 192000.
    def resp(b, a):
        z = np.exp(-1j*2*np.pi*F/Fs); return 20*np.log10(abs((b[0]+b[1]*z+b[2]*z*z)/(a[0]+a[1]*z+a[2]*z*z)))
    names = ['treble0', 'treble25', 'treble75', 'treble100']
    Y = np.concatenate([[float(R(c, LV)[int(f)]['gain_db'])-float(R('center', LV)[int(f)]['gain_db']) for f in F] for c in names])
    def model(q):
        fl, fb, qb, fh, fb2, qb2 = q[:6]; g = q[6:].reshape(4, 4); out = []
        for i in range(4):
            out.append(resp(*rbj('l', fl, .7, g[i, 0]))+resp(*rbj('p', fb, qb, g[i, 1]))+resp(*rbj('p', fb2, qb2, g[i, 2]))+resp(*rbj('h', fh, .7, g[i, 3])))
        return np.concatenate(out)
    best = None; rng = np.random.default_rng(3)
    for _ in range(40):
        q0 = np.concatenate([[rng.uniform(60, 400), rng.uniform(500, 3000), rng.uniform(.4, 2), rng.uniform(1500, 6000), rng.uniform(3000, 9000), rng.uniform(.4, 2)], rng.normal(0, 2, 16)])
        lo = np.concatenate([[30, 200, .3, 800, 1500, .3], -15*np.ones(16)]); hi = np.concatenate([[600, 5000, 4, 9000, 14000, 4], 15*np.ones(16)])
        try: s = least_squares(lambda q: model(q)-Y, q0, bounds=(lo, hi), max_nfev=300)
        except Exception: continue
        if best is None or s.cost < best.cost: best = s
    q = best.x
    print('treble rms', round(float(np.sqrt(np.mean(best.fun**2))), 2), 'max', round(float(np.max(abs(best.fun))), 2))
    print('LS Hz, bell1 Hz/Q, HS Hz, bell2 Hz/Q:', np.round(q[:6], 4)); print('gains (rows 0/25/75/100 %; cols LS, bell1, bell2@4.2k, HS):'); print(np.round(q[6:].reshape(4, 4), 4))

if __name__ == '__main__':
    if sys.argv[1] == 'bass': fit_bass(load()[0])
    elif sys.argv[1] == 'treble': fit_treble(load()[0])
    elif sys.argv[1] == 'fuzz':
        R, e00, lin = load(); fit_fuzz(np.load(sys.argv[2]), R, e00)
    else: main()
