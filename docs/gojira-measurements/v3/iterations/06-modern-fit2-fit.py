#!/usr/bin/env python3
"""06-modern-fit2 · Modern Fuzz: identification of the level-dependent tone path, the Bass shelf law and the Fuzz anchors below 25 %.

  uv run --offline --with numpy --with scipy python3 docs/gojira-measurements/v3/iterations/06-modern-fit2-fit.py <task> <model.json> [errors.json]

Tasks (the model JSON is both input and output; 06-modern-fit2-model.json is the final one):
  eval <cases..>   sweep errors of the simulated chain (-84/-36/-12 dBFS, 26 frequencies) for knob cases ('bass0', 'treble75', ...)
  bass_post        post Bass shelf (DC gain dB, centre Hz) at Bass 0/25/75/100 from the limited state (-12 dBFS)
  fuzzlo           gain / HP corner / Q of the extra Fuzz anchors 6.25 and 18.75 %
  corr             CORR tables (small-signal correction of the parallel low-level path) from the -84 dBFS residual of the model without CORR
  calib            closed-loop refit of the CORR tables against the errors measured on the C++ core (06-modern-fit2-sweepcmp.py -> errors.json)
  export           prints the C++ text of the new kModern members (06-modern-fit2-export.py writes them into FuzzVintage.h)

Measured fact (06-modern-fit2.md): the reference Bass/Treble depth is shallow below about -60 dBFS and full from about -45 dBFS. A pre/post pair of
linear filters cannot give that (the transition would follow the clipper, about 12 dB later); a static bell-shaped low-level path
r(u) = u/(1+(u/T)^2) with y = clip(u) - r + CORR(r) does: CORR is the (small-signal minus limited-state) response, r vanishes above a few T.
The centre setting keeps its own correction on the part of r above 6 kHz only, so that 200 Hz harmonics see CORR = 1 exactly.
Model: the simulated chain of FuzzVintage.h at 4x (no ADAA). Held-out knob positions (12.5/37.5/62.5/87.5 %) are never used here.
"""
import csv, json, math, sys
from pathlib import Path
import numpy as np
from scipy.optimize import least_squares
from scipy.interpolate import PchipInterpolator
from scipy.signal import lfilter

HERE = Path(__file__).parent
SR, OS = 48000, 4
FS = SR*OS
KA, KW = 0.65032198, 0.34270960
POS = np.array([0, .25, .5, .75, 1.0])
FPOS = np.array([0, .0625, .1875, .25, .5, .75, 1.0])   # Fuzz anchors (6.25 and 18.75 % added in 06-modern-fit2: the reference LF roll-off appears between 0 and 25 %)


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
def clip(u, ap, an): return np.where(u >= 0, ap*knee(u/ap), an*knee(u/an))
def rbj(kind, f, q, g):
    A = 10**(g/40); w = 2*math.pi*min(f, .45*FS)/FS; c = math.cos(w); al = math.sin(w)/(2*q); r = 2*math.sqrt(A)*al
    if kind == 'p': b = [1+al*A, -2*c, 1-al*A]; a = [1+al/A, -2*c, 1-al/A]
    if kind == 'l': b = [A*((A+1)-(A-1)*c+r), 2*A*((A-1)-(A+1)*c), A*((A+1)-(A-1)*c-r)]; a = [(A+1)+(A-1)*c+r, -2*((A-1)+(A+1)*c), (A+1)+(A-1)*c-r]
    if kind == 'h': b = [A*((A+1)+(A-1)*c+r), -2*A*((A-1)+(A+1)*c), A*((A+1)+(A-1)*c-r)]; a = [(A+1)-(A-1)*c+r, 2*((A-1)-(A+1)*c), (A+1)-(A-1)*c-r]
    return np.array(b)/a[0], np.array(a)/a[0]
def tone(f, level):
    t = np.arange(round(0.2*FS))/FS; return np.sin(2*np.pi*f*t)*10**(level/20)
def sine_fit(y, f, nh=5):
    t = np.arange(len(y))/FS; cols = [np.ones_like(t)]
    for k in range(1, nh+1): cols += [np.sin(2*np.pi*k*f*t), np.cos(2*np.pi*k*f*t)]
    a = np.linalg.lstsq(np.stack(cols, 1), y, rcond=None)[0]
    return [float(np.hypot(a[1+2*i], a[2+2*i])) for i in range(nh)]
def measure(y, f):
    seg = y[round(.1*FS):round(.2*FS)]; amps = sine_fit(seg, f); ac = seg-seg.mean()
    return amps, float(np.sqrt(np.mean(ac**2)))
def db(x): return 20*np.log10(max(x, 1e-12))

# ---------------- model ----------------
# centre vector: hp_f hp_q gain_db clip_pos neg_ratio lp_f ls_f ls_db out_db bias beta env_f kappa s in_pos in_ratio lp2_f corr_T
CNAMES = ['hp_f', 'hp_q', 'gain_db', 'clip_pos', 'neg_ratio', 'lp_f', 'ls_f', 'ls_db', 'out_db', 'bias', 'beta', 'env_f', 'kappa', 's', 'in_pos', 'in_ratio', 'lp2_f', 'corr_T', 'lp3_f']
C0 = np.array([60.80965, 0.17127, 36.84162, 0.33398, 0.20014, 2926.877, 60.55989, 2.11782, -9.57487, 0.5771, 0.06658, 4.55447, 0.16305, 0.7597, 1.93247, 0.21193, 9242.56, 0.03, 1e5])
FUZZ_G = np.array([0.4863, 30.7587, 36.84162, 40.0377, 41.8532]); FUZZ_HP = np.array([7.5131, 60.80965, 60.80965, 60.80965, 60.80965]); FUZZ_Q = np.array([0.2808, 0.17127, 0.17127, 0.17127, 0.17127])
TRE_HZ = [289.35, 790.03, 1433.27, 9153.89]; TRE_Q = [0.7, 0.5165, 0.7, 2.1536]; TRE_KIND = ['l', 'p', 'h', 'p']
TRE_DB = np.array([[-0.2258, -7.5898, -15.0, 7.2627], [-0.0714, -3.8509, -4.5975, 3.0152], [0, 0, 0, 0], [0.0611, 3.5226, 3.9048, -2.0513], [-0.1475, 6.4296, 12.4684, -3.1705]])
# CORR sections (the parallel low-level path, see docs): kind, Hz, Q. Gain of each section = sum over controls of the table value at the knob.
SEC = [('l', 60.0, 0.7), ('p', 150.0, 0.8), ('p', 450.0, 0.7), ('p', 1400.0, 0.7), ('p', 3000.0, 0.7), ('p', 6000.0, 1.0), ('p', 10500.0, 1.2), ('h', 8000.0, 0.7), ('p', 8200.0, 2.0)]
# Centre correction: its own three sections on the part of r above 6 kHz (2nd-order Butterworth high-pass): below 3 kHz it is exactly 1, so the centre setting stays free of the third-order products of r (THD V3.b)
SEC_C = [('p', 10500.0, 1.2), ('h', 8000.0, 0.7), ('p', 8200.0, 2.0)]
CORR_HP_HZ = 6000.0


def default_model():
    n = len(SEC)
    return dict(c=C0.copy(), fuzz_g=np.insert(FUZZ_G, 1, [FUZZ_G[0]+8, FUZZ_G[1]-3]), fuzz_hp=np.insert(FUZZ_HP, 1, [20.0, 50.0]), fuzz_q=np.insert(FUZZ_Q, 1, [0.25, 0.2]),
                bass_d=np.array([-21.1, -1.5, 0.0, 1.6, 18.5]), bass_fc=np.array([141.5, 203.0, 250.0, 229.0, 128.5]),   # post Bass shelf: DC gain dB and geometric centre Hz at the anchors
                tre_post=TRE_DB.copy(), cb_d=np.zeros(5), cb_fc=np.array([141.5, 203.0, 250.0, 229.0, 128.5]), corr_c=np.zeros(len(SEC_C)), corr_f=np.zeros((7, n)), corr_b=np.zeros((5, n)), corr_t=np.zeros((5, n)))


def bass_shelf(m, k, floor=0.05):
    """DC gain (dB) and geometric centre (Hz) of the post Bass shelf at knob k (0..1): ln|D| and ln fc are linear between anchors (exponential pot law)."""
    ad = np.log(np.maximum(np.abs(m['bass_d']), floor)); ad[2] = math.log(floor)
    D = math.copysign(math.exp(np.interp(k, POS, ad)), k-.5) if abs(k-.5) > 1e-9 else 0.0
    return D, float(np.exp(np.interp(k, POS, np.log(m['bass_fc']))))
def bass_law_weights(m, k, floor=0.05):
    """(lo, hi, w_hi): interpolation between the Bass anchors follows the depth law of the post shelf, not the knob position."""
    ad = np.maximum(np.abs(m['bass_d']), floor); ad[2] = floor
    i = min(3, int(k*4.0)); a, b = ad[i], ad[i+1]
    D = abs(bass_shelf(m, k)[0]); lo, hi = (i, i+1) if b >= a else (i+1, i)
    w = (min(max(D, min(a, b)), max(a, b))-min(a, b))/(max(a, b)-min(a, b))
    return lo, hi, w
def bass_table(m, tab, k):
    lo, hi, w = bass_law_weights(m, k); return tab[lo]+w*(tab[hi]-tab[lo])
def corr_gains(m, fuzz, bass, treble):
    return np.array([np.interp(fuzz, FPOS, m['corr_f'][:, i]) + np.interp(treble, POS, m['corr_t'][:, i]) for i in range(len(SEC))]) + bass_table(m, m['corr_b'], bass)
def chain(x, m, fuzz=.5, bass=.5, treble=.5, post=True, corr=True):
    c = m['c']; hp_f, hp_q, g, ap, ratio, lp_f, ls_f, ls_db, og, bias, beta, env_f, kappa, s, cin, rin, lp2, T, lp3 = c[:19]
    g = 20*math.log10(float(np.interp(fuzz, FPOS, 10**(m['fuzz_g']/20)))); hp_f = float(np.exp(np.interp(fuzz, FPOS, np.log(m['fuzz_hp'])))); hp_q = float(np.interp(fuzz, FPOS, m['fuzz_q']))
    x = clip(x, cin, cin*rin)
    u = lfilter(*bq_hp(hp_f, hp_q), x)*10**(g/20)
    env = lfilter(*lp1(env_f), np.abs(u))
    arg = u+bias*ap+beta*env+kappa*u*u/(1+(u/s)**2)
    y = clip(arg, ap, ap*ratio)
    if corr:   # low-level parallel path: bell-shaped static nonlinearity r(u) filtered by CORR, replaces its own linear part
        r = u/(1+(u/T)**2); gs = corr_gains(m, fuzz, bass, treble); rf = r
        for (kind, f, q), gg in zip(SEC, gs):
            if abs(gg) > 1e-6: rf = lfilter(*rbj(kind, f, q, float(gg)), rf)
        D, fc = (bass_table(m, m['cb_d'], bass), float(np.exp(bass_table(m, np.log(m['cb_fc']), bass))))
        if abs(D) > 1e-6: rf = lfilter(*shelf1(fc*10**(D/40), fc*10**(-D/40)), rf)
        rhf = lfilter(*bq_hp(CORR_HP_HZ, 0.70710678), r); rc = rhf
        for (kind, f, q), gg in zip(SEC_C, m['corr_c']):
            if abs(gg) > 1e-6: rc = lfilter(*rbj(kind, f, q, float(gg)), rc)
        y = y-r+rf+(rc-rhf)
    if post:
        y = lfilter(*shelf1(ls_f*10**(ls_db/20), ls_f), y); y = lfilter(*lp1(lp_f), y); y = lfilter(*lp1(lp2), y); y = lfilter(*lp1(lp3), y)
        D, fc = bass_shelf(m, bass); y = lfilter(*shelf1(fc*10**(D/40), fc*10**(-D/40)), y)
        for k, kind in enumerate(TRE_KIND):
            y = lfilter(*rbj(kind, TRE_HZ[k], TRE_Q[k], float(np.interp(treble, POS, m['tre_post'][:, k]))), y)
    return y*10**(og/20)


# ---------------- data ----------------
def read_rows(*names):
    rows = []
    for n in names:
        p = HERE/n
        if p.exists(): rows += list(csv.DictReader(open(p)))
    return rows
REFROWS = read_rows('06-modern-ref.csv', '06-modern-fit2-anchors.csv', '06-modern-fit2-fuzzlo.csv')            # fit set (NO held-out)
def R(case, level, rows=REFROWS):
    return {int(r['f']): float(r['gain_db']) for r in rows if r['case'] == case and r['level'] == str(level) and not r['f'].startswith('long')}
FREQS = sorted(R('center', -84))
LEVELS = (-84, -36, -12)
LEVROWS = read_rows('06-modern-fit2-levels.csv')                                  # level transition set (8 frequencies x 12 levels)
LV_EXTRA = (-72, -60, -54, -48, -42, -30, -24, -18, -6)
def level_res(m, case, levels=LV_EXTRA, w=0.6):
    kn = case_knobs(case); out = []
    for lv in levels:
        ref = R(case, lv, LEVROWS)
        for f in sorted(ref):
            amps, _ = measure(chain(tone(f, lv), m, **kn), f); out.append(w*(db(amps[0])-lv-ref[f]))
    return np.array(out)
def case_knobs(case):
    for key in ('fuzz', 'bass', 'treble'):
        if case.startswith(key) and case != 'center':
            d = dict(fuzz=.5, bass=.5, treble=.5); d[key] = float(case[len(key):])/100; return d
    return dict(fuzz=.5, bass=.5, treble=.5)
def sweep_res(m, case, levels=LEVELS, rows=REFROWS, fmax=None, w_small=1.0):
    kn = case_knobs(case); out = []
    for lv in levels:
        ref = R(case, lv, rows)
        if not ref: continue
        for f in FREQS:
            if fmax and f > fmax: continue
            amps, _ = measure(chain(tone(f, lv), m, **kn), f)
            out.append((w_small if lv == -84 else 1.0)*(db(amps[0])-lv-ref[f]))
    return np.array(out)
def stats(r): return 'rms %.2f max %.2f' % (np.sqrt(np.mean(r**2)), np.max(abs(r)))


def save(m, path):
    json.dump({k: (v.tolist() if isinstance(v, np.ndarray) else v) for k, v in m.items()}, open(path, 'w'), indent=1)
def load_model(path):
    m = json.load(open(path)); return {k: (np.array(v) if isinstance(v, list) else v) for k, v in m.items()}


# ---------------- tasks ----------------
def small_targets(m, case):
    """CORR targets at -84 dBFS: reference minus model without CORR, dB per frequency."""
    kn = case_knobs(case); ref = R(case, -84); out = []
    for f in FREQS:
        amps, _ = measure(chain(tone(f, -84), m, corr=False, **kn), f); out.append(ref[f]-(db(amps[0])+84))
    return np.array(out)
def sec_response(gs):
    F = np.array(FREQS, float); z = np.exp(-1j*2*np.pi*F/FS); tot = np.zeros(len(F))
    for (kind, f, q), g in zip(SEC, gs):
        b, a = rbj(kind, f, q, float(g)); tot += 20*np.log10(abs((b[0]+b[1]*z+b[2]*z*z)/(a[0]+a[1]*z+a[2]*z*z)))
    return tot
def _H(b, a, z): return (b[0]+b[1]*z+b[2]*z*z)/(a[0]+a[1]*z+a[2]*z*z)
def center_D(gs):
    """Complex (Hc - 1) * Hhp: the centre correction as it adds to the filtered copy of r."""
    F = np.array(FREQS, float); z = np.exp(-1j*2*np.pi*F/FS)
    Hc = np.ones(len(F), complex)
    for (kind, f, q), g in zip(SEC_C, gs): Hc = Hc*_H(*rbj(kind, f, q, float(g)), z)
    return (Hc-1)*_H(*bq_hp(CORR_HP_HZ, 0.70710678), z)
def case_complex(gs, shelf=None):
    """Complex response of the shared CORR sections (and the Bass shelf)."""
    F = np.array(FREQS, float); z = np.exp(-1j*2*np.pi*F/FS); H = np.ones(len(F), complex)
    for (kind, f, q), g in zip(SEC, gs): H = H*_H(*rbj(kind, f, q, float(g)), z)
    if shelf is not None:
        D, fc = shelf; H = H*(1j*F+fc*10**(D/40))/(1j*F+fc*10**(-D/40))
    return H
def center_db(gs):
    """dB response of 1 + (Hc - 1) * Hhp over the sweep frequencies (centre correction on the part of r above CORR_HP_HZ)."""
    F = np.array(FREQS, float); z = np.exp(-1j*2*np.pi*F/FS)
    def H(b, a): return (b[0]+b[1]*z+b[2]*z*z)/(a[0]+a[1]*z+a[2]*z*z)
    Hc = np.ones(len(F), complex)
    for (kind, f, q), g in zip(SEC_C, gs): Hc = Hc*H(*rbj(kind, f, q, float(g)))
    Hh = H(*bq_hp(CORR_HP_HZ, 0.70710678))
    return 20*np.log10(abs(1+(Hc-1)*Hh))
def fit_sections(target, free=None, ridge=0.04):
    """dB gains of the SEC sections matching target (free: indices allowed to move, others stay 0)."""
    idx = list(range(len(SEC))) if free is None else list(free)
    def full(q):
        g = np.zeros(len(SEC)); g[idx] = q; return g
    s = least_squares(lambda q: np.concatenate([sec_response(full(q))-target, ridge*q]), np.zeros(len(idx)),  # small ridge: no huge opposing gains
                        bounds=(-24*np.ones(len(idx)), 24*np.ones(len(idx))))
    return full(s.x), s.fun[:len(target)]
def task_bass_post(m, path):
    """Bass post shelf anchors (D, fc) from the limited state (-12 dBFS) of bass0/25/75/100 against the centre."""
    c = R('center', -12); F = np.array(FREQS, float)
    def H(D, fc): return 20*np.log10(abs((1j*F+fc*10**(D/40))/(1j*F+fc*10**(-D/40))))
    for ai, case in ((0, 'bass0'), (1, 'bass25'), (3, 'bass75'), (4, 'bass100')):
        y = np.array([R(case, -12)[f]-c[f] for f in FREQS]); best = None
        for D0, fc0 in ((-15, 150), (-3, 200), (3, 200), (15, 130)):
            s = least_squares(lambda q: H(q[0], math.exp(q[1]))-y, [D0, math.log(fc0)], bounds=([-40, math.log(20)], [40, math.log(3000)]))
            if best is None or s.cost < best.cost: best = s
        m['bass_d'][ai] = best.x[0]; m['bass_fc'][ai] = math.exp(best.x[1]); print(case, 'D %.2f dB fc %.1f Hz' % (m['bass_d'][ai], m['bass_fc'][ai]), stats(best.fun), flush=True)
    save(m, path)
def task_fuzzlo(m, path):
    """gain / HP corner / Q of the Fuzz 6.25 and 18.75 % anchors."""
    for ai, case in ((1, 'fuzz6.25'), (2, 'fuzz18.75')):
        def res(q):
            mm = dict(m); mm['fuzz_g'] = m['fuzz_g'].copy(); mm['fuzz_hp'] = m['fuzz_hp'].copy(); mm['fuzz_q'] = m['fuzz_q'].copy()
            mm['fuzz_g'][ai], mm['fuzz_hp'][ai], mm['fuzz_q'][ai] = q[0], math.exp(q[1]), q[2]
            return sweep_res(mm, case)
        q0 = [m['fuzz_g'][ai], math.log(m['fuzz_hp'][ai]), m['fuzz_q'][ai]]
        s = least_squares(res, q0, bounds=([-20, math.log(3), 0.1], [60, math.log(600), 2]), diff_step=1e-3, max_nfev=50)
        m['fuzz_g'][ai], m['fuzz_hp'][ai], m['fuzz_q'][ai] = s.x[0], math.exp(s.x[1]), s.x[2]
        print(case, 'gain %.2f dB hp %.1f Hz Q %.3f' % (m['fuzz_g'][ai], m['fuzz_hp'][ai], m['fuzz_q'][ai]), stats(s.fun), flush=True)
    save(m, path)
TABS = {'fuzz': 'corr_f', 'bass': 'corr_b', 'treble': 'corr_t'}
def case_params(m, kind, ai):
    return np.concatenate([[m['cb_d'][ai], math.log(m['cb_fc'][ai])], m['corr_b'][ai]]) if kind == 'bass' else np.array(m[TABS[kind]][ai], float)
def case_db(q, kind, D):
    """dB of the total CORR of a case: shared sections (+ Bass shelf) plus the centre correction (additive, as in the filter)."""
    if kind == 'bass': H = case_complex(q[2:], shelf=(q[0], math.exp(q[1])))
    else: H = case_complex(q)
    return 20*np.log10(abs(H+D))
def fit_case(m, kind, ai, target_db, ridge):
    D = center_D(m['corr_c']); n = len(SEC)
    lo = np.concatenate([[-40, math.log(20)], -24*np.ones(n)]) if kind == 'bass' else -24*np.ones(n)
    hi = np.concatenate([[40, math.log(3000)], 24*np.ones(n)]) if kind == 'bass' else 24*np.ones(n)
    inits = [case_params(m, kind, ai)]
    if kind == 'bass': inits += [np.concatenate([[d0, math.log(f0)], np.zeros(n)]) for d0, f0 in ((12, 150), (-8, 150), (3, 200), (-3, 200))]
    best = None
    for q0 in inits:
        sol = least_squares(lambda q: np.concatenate([case_db(q, kind, D)-target_db, ridge*(q[2:] if kind == 'bass' else q)]), np.clip(q0, lo+1e-9, hi-1e-9), bounds=(lo, hi))
        if best is None or sol.cost < best.cost: best = sol
    q = best.x
    if kind == 'bass': m['cb_d'][ai] = q[0]; m['cb_fc'][ai] = math.exp(q[1]); m['corr_b'][ai] = q[2:]
    else: m[TABS[kind]][ai] = q
    return best.fun[:len(target_db)]
ANCHORS = [(f'{k}{p}', k, i) for k in ('bass', 'treble') for i, p in ((0, 0), (1, 25), (3, 75), (4, 100))] + [(f'fuzz{p}', 'fuzz', i) for i, p in ((0, 0), (1, 6.25), (2, 18.75), (3, 25), (5, 75), (6, 100))]
def task_calib(m, path, errjson):
    """Closed-loop correction of the CORR tables with the errors measured on the C++ core (errors.json from sweepcmp.py, -84 dBFS):
    every anchor case is refitted to (its present response - the error measured on the core)."""
    E = json.load(open(errjson)); D = center_D(m['corr_c'])
    for case, kind, ai in ANCHORS:
        if case not in E: continue
        err = np.array(E[case]['-84']); tgt = case_db(case_params(m, kind, ai), kind, D)-err
        res = fit_case(m, kind, ai, tgt, 0.002 if kind == 'treble' else 0.04)
        print(case, 'max |err| %.2f, refit residual %.2f' % (abs(err).max(), abs(res).max()), flush=True)
    save(m, path)
def task_corr(m, path):
    tg = {}
    for case in ['center'] + [c[0] for c in ANCHORS]:
        t = small_targets(m, case); tg[case] = t; print(case, 'target rms %.2f max %.2f' % (np.sqrt(np.mean(t**2)), abs(t).max()), flush=True)
    sc = least_squares(lambda q: np.concatenate([center_db(q)-tg['center'], 0.04*q]), np.zeros(len(SEC_C)), bounds=(-24*np.ones(len(SEC_C)), 24*np.ones(len(SEC_C))))
    m['corr_c'] = sc.x; print('corr_c', np.round(sc.x, 2), stats(sc.fun[:len(FREQS)]))   # centre: HF only (see SEC_C)
    for case, kind, ai in ANCHORS:
        res = fit_case(m, kind, ai, tg[case], 0.04); print(case, stats(res), flush=True)
    save(m, path)

def task_export(m):
    """C++ text of the new kModern members (corrT, bass table, CORR tables) and the post low-pass."""
    def a(v): return '{' + ', '.join('%.6g' % x for x in v) + '}'
    def t(v): return '{{' + ',\n          '.join(a(r) for r in v) + '}}'
    print('postLp3Hz', '%.6g' % m['c'][18], ' corrT', '%.6g' % m['c'][17])
    print('bassD', a(m['bass_d']), 'bassFc', a(m['bass_fc']))
    print('corrCentre', a(m['corr_c']), [x[0] for x in SEC_C], [x[1] for x in SEC_C], [x[2] for x in SEC_C], 'hp', CORR_HP_HZ)
    for k in ('corr_f', 'corr_b', 'corr_t'): print(k, t(m[k]))
    print('kCorrKind', [x[0] for x in SEC], 'kCorrHz', [x[1] for x in SEC], 'kCorrQ', [x[2] for x in SEC])


if __name__ == '__main__':
    task = sys.argv[1]; path = sys.argv[2] if len(sys.argv) > 2 else None
    m = load_model(path) if path and Path(path).exists() else default_model()
    if task == 'eval':
        for case in sys.argv[3:]: print(case, stats(sweep_res(m, case)))
    elif task == 'bass_post': task_bass_post(m, path)
    elif task == 'corr': task_corr(m, path)
    elif task == 'fuzzlo': task_fuzzlo(m, path)
    elif task == 'calib': task_calib(m, path, sys.argv[3])
    elif task == 'export': task_export(m)
