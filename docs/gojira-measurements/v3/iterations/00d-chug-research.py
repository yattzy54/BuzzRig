# 00d-chug-research: what a palm-mute low-band ducker does before and after a high-gain amp, and three own laws.
# usage: uv run --with numpy --with scipy python 00d-chug-research.py CMD --work DIR [...]
#   principle   static cuts of the low band (0..80 dB) through the amp, DI_A*
#   tune        parameter grid of the laws R, E, S on DI_A* + low
#   labels, explain, tune2, match, regen   label check, levels over time, second grid, strength matching, low end made by the amp
#   eval        the frozen settings (FROZEN below) on --set A or B
# DIR holds: r/{thall,legacy,adv}/<series>_cNNN.npy (from 00d-tc09-tail.py render), proto, amp cache.
# Definitions and pass rules: 00d-chug-research-criteria.txt (written before the first measurement).
import argparse, csv, hashlib, importlib.util, itertools, subprocess as sp, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import numpy as np
from scipy import signal

SR = 48000
HERE = Path(__file__).resolve().parent
A_SET, B_SET = ('A01', 'A02', 'A03', 'A04', 'A06'), ('B01', 'B02')
AMPS = {'buzz': 3, 'hot': 2}
# law=... settings chosen on DI_A* and low; filled in after `tune`, `tune2`, `match`, before DI_B* was opened
_E, _R = dict(law='E', fdet=500, hold=150, thr=-6, range=12), dict(law='R', fdet=800, slowA=80, slowR=60, rel=25, rhold=120, thr=6, range=12)
FROZEN = {'E 50': dict(_E, depth=12), 'E 100': dict(_E, depth=60), 'R 50': dict(_R, depth=15), 'R 100': dict(_R, depth=60)}
CACHE = True                                   # tune: only the reference is cached (disk)

ap = argparse.ArgumentParser()
ap.add_argument('cmd'); ap.add_argument('--work', type=Path, required=True)
ap.add_argument('--di', type=Path); ap.add_argument('--tail', type=Path, help='00d-tc09-tail.py')
ap.add_argument('--renderer', type=Path); ap.add_argument('--set', default='A'); ap.add_argument('--low', type=Path, help='thall-chug-tc05/inputs'); ap.add_argument('--label-ms', type=int, default=5, help='RMS window of the L5 label'); ap.add_argument('--label', default='hf', choices=('l5', 'hf'))
a = ap.parse_args()
sys.dont_write_bytecode = True
sys.argv = ['x']
spec = importlib.util.spec_from_file_location('tail', a.tail); T = importlib.util.module_from_spec(spec); spec.loader.exec_module(T)
(a.work / 'amp').mkdir(exist_ok=True); LAB = a.label_ms * SR // 1000


def db(p): return 10 * np.log10(p + 1e-20)


def band(x, lo, hi):
    """zero-phase FFT band, 4th-order Butterworth magnitude edges (as in TC-07/TC-09)"""
    n = 1 << int(np.ceil(np.log2(len(x) + 8192))); f = np.fft.rfftfreq(n, 1 / SR)
    m = 1 / np.sqrt(1 + (lo / np.maximum(f, 1e-3)) ** 8) / np.sqrt(1 + (f / hi) ** 8)
    return np.fft.irfft(np.fft.rfft(x, n) * m, n)[:len(x)]


class Series:
    def __init__(s, name):
        s.name = name; s.x = T.read_wav(a.di / f'DI_{name}.wav')
        ev = T.onsets(s.x); s.ev = []; hf = band(s.x, 1000, 5000)
        for n, st, en in ev:
            r = np.array([np.sqrt(np.mean(s.x[p:p + LAB] ** 2)) for p in range(st, min(st + int(1.5 * SR), len(s.x) - LAB), 240)])
            if len(r) < 8: continue
            k = int(np.argmax(r[:16])); low = np.nonzero(r[k:] < r[k] * 10 ** (-15 / 20))[0]
            t15 = (low[0] * 5) if len(low) else 9999
            cls = 'mute' if t15 < 120 else 'open' if t15 >= 500 and en - st >= .5 * SR else 'mid'
            if a.label == 'hf' and a.cmd != 'labels':       # damped = 'mute', ringing = 'open'
                cls = 'mid'
                if en - st >= .12 * SR:
                    w = [db(np.mean(hf[p:p + 960] ** 2)) for p in range(st, st + int(.12 * SR), 240)]
                    i = int(np.argmax(w[:6])); fall = w[i] - w[min(i + 16, len(w) - 1)]
                    cls = 'mute' if fall >= 12 else 'open' if fall <= 6 else 'mid'
            s.ev.append((st, en, cls))


def proto(x, p):
    with tempfile.TemporaryDirectory() as td:
        i, o = Path(td) / 'i', Path(td) / 'o'; i.write_bytes(x.astype('<f4').tobytes())
        sp.run([a.work / 'proto', i, o] + [f'{k}={v}' for k, v in p.items()], check=True)
        return np.frombuffer(o.read_bytes(), '<f4').astype(float)


def amp(x, ch):
    """built-in amp model + default cab; mono sum. Cached by content."""
    import wave, struct
    h = hashlib.sha256(x.astype('<f4').tobytes() + ch.encode()).hexdigest()[:24]
    c = a.work / 'amp' / f'{h}.npy'
    if not c.exists():
        with tempfile.TemporaryDirectory() as td:
            i, o = Path(td) / 'i.wav', Path(td) / 'o.wav'
            d = np.repeat(x.astype('<f4')[:, None], 2, 1).tobytes()
            i.write_bytes(b'RIFF' + struct.pack('<I', 36 + len(d)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 3, 2, SR, SR * 8, 8, 32) + b'data' + struct.pack('<I', len(d)) + d)
            sp.run([str(a.renderer), '--all-off', '--in', str(i), '--out', str(o), '--quiet', '--compensate-latency', '--set', 'ampSecOn=1',
                    '--set', 'cabSecOn=1', '--set', 'ampUseNam=0', '--set', f'ampChannel={AMPS[ch]}'], check=True, stdout=sp.DEVNULL)
            y = read_mono(o)
        if not CACHE: return y
        np.save(c, y.astype('<f4'))
    return np.load(c).astype(float)


def read_mono(p):
    d = Path(p).read_bytes(); pos = 12
    while True:
        cid, n = d[pos:pos + 4], int.from_bytes(d[pos + 4:pos + 8], 'little')
        if cid == b'fmt ': bits = int.from_bytes(d[pos + 22:pos + 24], 'little'); ch = int.from_bytes(d[pos + 10:pos + 12], 'little')
        if cid == b'data': break
        pos += 8 + n + (n & 1)
    d = d[pos + 8:pos + 8 + n]
    if bits == 32: v = np.frombuffer(d, '<f4').astype(float)
    else:
        u = np.frombuffer(d, np.uint8).reshape(-1, 3).astype(np.int32); v = u[:, 0] | u[:, 1] << 8 | u[:, 2] << 16
        v = np.where(v >= 1 << 23, v - (1 << 24), v) / 8388608.
    return v.reshape(-1, ch).mean(1)


def lev(b, st, en, w0, w1):
    A, Z = st + int(w0 * SR), min(en, st + int(w1 * SR))
    return db(np.mean(b[A:Z] ** 2)) if Z - A >= 240 else np.nan


B_LOW, B_ATK, B_MID = (60, 250), (1000, 5000), (250, 1000)
CELLS = [(b, w) for b in ((20, 60), (60, 120)) for w in ((0, .02), (.02, .1))]


def measure(sers, engines, amps=AMPS):
    """engines: {name: fn(series) -> pre-amp signal}. Returns {name: {metric: value}} and raw arrays."""
    raw = {n: dict(k1m=[], k1o=[], k1x=[], k2=[], k3=[], atkpre=[], midm=[], din=[], dout=[], click=[], cells=[[] for _ in CELLS]) for n in engines}
    for s in sers:
        x = s.x; pre = {n: f(s) for n, f in engines.items()}
        n0 = min(len(v) for v in pre.values())
        g1 = proto(x, dict(law='static', depth=0))
        ref_low, ref_atk = band(x, *B_LOW), band(x, *B_ATK); ref_cell = {b: band(x, *b) for b in {c[0] for c in CELLS}}
        hfx = band(x, 1000, 20000)
        amp0 = {c: amp(x, c) for c in amps}
        A0 = {c: (band(v, *B_LOW), band(v, *B_ATK), band(v, *B_MID)) for c, v in amp0.items()}
        with ThreadPoolExecutor(3) as ex:
            aout = dict(zip([(n, c) for n in pre for c in amps], ex.map(lambda t: amp(pre[t[0]], t[1]), [(n, c) for n in pre for c in amps])))
        for n, y in pre.items():
            R = raw[n]; yl, ya = band(y, *B_LOW), band(y, *B_ATK); cell = {b: band(y, *b) for b in ref_cell}
            base = np.load(a.work / f'r/adv/{s.name}_c000.npy').astype(float) if n.startswith('adv') else x if n == 'dry' else g1
            add = band(y - base, 1000, 20000)
            Y = {c: (band(aout[(n, c)], *B_LOW), band(aout[(n, c)], *B_ATK), band(aout[(n, c)], *B_MID)) for c in amps}
            for st, en, cls in s.ev:
                if lev(ref_low, st, en, 0, .12) < -70: continue
                for c in amps:
                    d = lev(Y[c][0], st, en, 0, .12) - lev(A0[c][0], st, en, 0, .12)
                    R[{'mute': 'k1m', 'open': 'k1o', 'mid': 'k1x'}[cls]].append(d)
                    if cls == 'mute':
                        R['k3'].append(lev(Y[c][1], st, en, 0, .02) - lev(A0[c][1], st, en, 0, .02))
                        R['midm'].append(lev(Y[c][2], st, en, 0, .12) - lev(A0[c][2], st, en, 0, .12))
                    if cls == 'open':
                        R['k2'].append(lev(Y[c][0], st, en, .15, .5) - lev(A0[c][0], st, en, .15, .5))
                for i, (b, (w0, w1)) in enumerate(CELLS):
                    v0 = lev(ref_cell[b], st, en, w0, w1)
                    R['cells'][i].append(lev(cell[b], st, en, w0, w1) - v0 if v0 > -80 else np.nan)
                if cls == 'mute':
                    R['din'].append(lev(ref_low, st, en, 0, .12)); R['dout'].append(lev(yl, st, en, 0, .12))
                    R['atkpre'].append(lev(ya, st, en, 0, .02) - lev(ref_atk, st, en, 0, .02))
                    R['click'].append(lev(add, st, en, 0, .02) - lev(hfx, st, en, 0, .02))
    return raw


def lowset(engines):
    """TC-05 low notes (30, E1..E2, -18/-30 dBFS), before the amp: change of 20-120 Hz at 0-0.1 s and 0.3-1.2 s"""
    rows = list(csv.DictReader(open(a.low / 'chug_slots.csv'))); s = argparse.Namespace(name='low', x=T.read_wav(a.low / 'tc05_chug_in.wav'))
    r = band(s.x, 20, 120); print('low notes: change of 20-120 Hz, 0-0.1 s median | 0.3-1.2 s median, worst')
    for n, f in engines.items():
        y = band(f(s), 20, 120); v = []
        for q in rows:
            p = int(float(q['start_s']) * SR); v.append([lev(y, p, p + 2 * SR, *w) - lev(r, p, p + 2 * SR, *w) for w in ((0, .1), (.3, 1.2))])
        v = np.array(v); print(f'  {n:34s} {np.median(v[:, 0]):7.2f} | {np.median(v[:, 1]):7.2f} {v[:, 1].min():7.2f}')


def pct(v, p): v = np.array(v); v = v[np.isfinite(v)]; return np.percentile(v, p) if len(v) else np.nan


def table(raw, thall=None):
    print(f'{"engine":26s} {"K1 mute":>8s} {"K1 open":>8s} {"K6 sel":>7s} {"K1 mid":>7s} | {"K2 med":>7s} {"p95|.|":>7s} | {"K3 med":>7s} {"p5":>6s} | {"slope":>6s} {"SD":>5s} | {"click95":>7s} | {"250-1k":>6s} | Thall: median/p95 of |err| 20-60: 0-20, 20-100; 60-120: 0-20, 20-100')
    for n, R in raw.items():
        d = np.array(R['dout']) - np.array(R['din']); sl = np.polyfit(R['din'], R['dout'], 1)[0] if len(d) > 2 else np.nan
        k1, ko = pct(R['k1m'], 50), pct(R['k1o'], 50)
        line = (f'{n:26s} {k1:8.2f} {ko:8.2f} {ko - k1:7.2f} {pct(R["k1x"], 50):7.2f} | {pct(R["k2"], 50):7.2f} {pct(np.abs(R["k2"]), 95):7.2f} | '
                f'{pct(R["k3"], 50):7.2f} {pct(R["k3"], 5):6.2f} | {sl:6.2f} {np.std(d):5.2f} | {pct(R["click"], 95):7.1f} | {pct(R["midm"], 50):6.2f} |')
        if thall:
            for i in range(len(CELLS)):
                e = np.abs(np.array(R['cells'][i]) - np.array(raw[thall]['cells'][i])); line += f' {pct(e, 50):5.1f}/{pct(e, 95):5.1f}'
        print(line)


def ext(eng, c): return lambda s: np.load(a.work / f'r/{eng}/{s.name}_c{c:03d}.npy').astype(float)


def law(**p): return lambda s: proto(s.x, p)


BASE = {'thall 50': ext('thall', 50), 'thall 100': ext('thall', 100), 'legacy 50': ext('legacy', 50), 'legacy 100': ext('legacy', 100),
        'adv 0': ext('adv', 0), 'adv 50': ext('adv', 50), 'adv 100': ext('adv', 100)}
sers = [Series(n) for n in {'A': A_SET, 'B': B_SET}.get(a.set, a.set.split(','))]
print('events mute/open/mid:', {s.name: tuple(sum(e[2] == c for e in s.ev) for c in ('mute', 'open', 'mid')) for s in sers})

if a.cmd == 'labels':                              # how much of the class label is carrier ripple in 5 ms windows
    for ms in (5, 20, 40):
        LAB = ms * SR // 1000
        for n in ('A02', 'A03', 'A06'):
            t = Series(n); print(ms, 'ms', n, {c: sum(e[2] == c for e in t.ev) for c in ('mute', 'open', 'mid')})

if a.cmd == 'principle':
    eng = {f'static {d:2d} dB': law(law='static', depth=d) for d in (0, 3, 6, 9, 12, 18, 24, 40, 80)}
    for ch in AMPS:
        print(f'== amp {ch}: low band (LR2, 226 Hz) lowered by a constant amount before the amp')
        table(measure(sers, eng, {ch: AMPS[ch]}))
    print('== processors'); table(measure(sers, {**BASE}), 'thall 50')

if a.cmd == 'tune':
    G = dict(itertools.chain(
        ((f'R f{f} sA{sa} sR{sr} r{rl} d{d}', dict(law='R', fdet=f, slowA=sa, slowR=sr, rel=rl, depth=d))
         for f in (300, 800) for sa in (30, 80) for sr in (60, 150) for rl in (25, 60) for d in (12, 30)),
        ((f'E h{h} t{t} d{d}', dict(law='E', hold=h, thr=t, range=12, depth=d)) for h in (40, 80, 120) for t in (-12, -4, 4) for d in (12, 30)),
        ((f'S sA{sa} sR{sr} t{t} d{d}', dict(law='S', slowA=sa, slowR=sr, thr=t, range=8, depth=d)) for sa in (60, 120, 250) for sr in (40, 120) for t in (1, 4) for d in (12, 30))))
    for s in sers: amp(s.x, 'buzz')
    CACHE = False
    eng = {n: law(**p) for n, p in G.items()}
    table(measure(sers, eng, {'buzz': 3})); lowset(eng)

if a.cmd == 'explain':
    W4 = ((0, .02), (.02, .06), (.06, .12), (.12, .2))
    raw = {}
    for s in sers:
        muted = [e for e in s.ev if e[2] == 'mute']; op = [e for e in s.ev if e[2] == 'open']
        cut = proto(s.x, dict(law='static', depth=80))
        for lab, sig in (('DI', s.x), ('BUZZ', amp(s.x, 'buzz')), ('BUZZ, no lows at input', amp(cut, 'buzz')), ('HOT', amp(s.x, 'hot')), ('HOT, no lows at input', amp(cut, 'hot'))):
            L, H = band(sig, 60, 250), band(sig, 1000, 5000)
            for cls, evs in (('mute', muted), ('open', op)):
                for st, en, _ in evs:
                    raw.setdefault((lab, cls), []).append([lev(b, st, en, *w) for b in (L, H) for w in W4])
    print('median level, dBFS: 60-250 Hz in 0-20 / 20-60 / 60-120 / 120-200 ms | 1-5 kHz same | low minus high in 0-120 ms steps')
    for k, v in raw.items():
        m = np.nanmedian(np.array(v), 0); print(f'{k[1]:5s} {k[0]:24s} n={len(v):3d} ' + ' '.join(f'{x:6.1f}' for x in m[:4]) + ' | ' + ' '.join(f'{x:6.1f}' for x in m[4:]) + ' | ' + ' '.join(f'{x:6.1f}' for x in m[:4] - m[4:]))

if a.cmd == 'tune2':
    G = dict(itertools.chain(
        ((f'R f800 sA80 sR60 h{h} t{t} rg{r}', dict(law='R', fdet=800, slowA=80, slowR=60, rel=25, rhold=h, thr=t, range=r, depth=24))
         for h in (40, 80, 120) for t in (6, 12) for r in (12, 24)),
        ((f'E f{f} h{h} t{t} rg{r}', dict(law='E', fdet=f, hold=h, thr=t, range=r, depth=24))
         for f in (300, 500) for h in (100, 150) for t in (-6, -2) for r in (12, 20))))
    for s in sers: amp(s.x, 'buzz')
    CACHE = False
    table(measure(sers, {n: law(**p) for n, p in G.items()}, {'buzz': 3}))

E0 = dict(law='E', fdet=500, hold=150, thr=-6, range=12)
R0 = dict(law='R', fdet=800, slowA=80, slowR=60, rel=25, rhold=120, thr=6, range=12)
if a.cmd == 'match':                               # depth and side variants for the two strengths, both amps
    G = {**{f'E d{d}': dict(E0, depth=d) for d in (12, 18, 36, 60)}, 'E t-12 d36': dict(E0, thr=-12, depth=36), 'E t-12 h200 d60': dict(E0, thr=-12, hold=200, depth=60),
         'E f800 d24': dict(E0, fdet=800, depth=24), **{f'R d{d}': dict(R0, depth=d) for d in (12, 18, 36)}, 'R t0 rh160 d36': dict(R0, thr=0, rhold=160, depth=36)}
    print('== existing processors'); table(measure(sers, {'allpass (no cut)': law(law='static', depth=0), **BASE}), 'thall 50')
    CACHE = False
    print('== own laws'); table(measure(sers, {n: law(**p) for n, p in G.items()}))

if a.cmd == 'eval':                                # frozen settings; --set A | A02,A03 | B
    eng = {'allpass (no cut)': law(law='static', depth=0), **BASE, **{n: law(**p) for n, p in FROZEN.items()}}
    CACHE = a.set != 'A'
    raw = measure(sers, eng); table(raw, 'thall 50'); lowset(eng)
    print('== distance to Thall 100 instead of Thall 50'); table({n: raw[n] for n in ('thall 100', 'legacy 100', 'adv 100', 'E 100', 'R 100')}, 'thall 100')

if a.cmd == 'regen':                               # added after eval, descriptive: how much low end the amp makes again
    # a steep zero-phase cut (Butterworth magnitude, 16th order, 300 Hz) leaves no low band at the input, unlike LR2
    r = {}
    for s in sers:
        n = 1 << int(np.ceil(np.log2(len(s.x) + 8192))); f = np.fft.rfftfreq(n, 1 / SR)
        steep = np.fft.irfft(np.fft.rfft(s.x, n) / np.sqrt(1 + (300 / np.maximum(f, 1e-3)) ** 32), n)[:len(s.x)]
        sig = {'LR2 80 dB': proto(s.x, dict(law='static', depth=80)), 'steep 300 Hz': steep}
        for b in ((60, 250), (60, 120)):
            for k, y in sig.items():
                for where, u, v in (('input', s.x, y), ('BUZZ', amp(s.x, 'buzz'), amp(y, 'buzz'))):
                    p, q = band(u, *b), band(v, *b)
                    r.setdefault((k, b, where), []).extend(lev(q, st, en, 0, .12) - lev(p, st, en, 0, .12) for st, en, c in s.ev if c == 'mute')
    for k, v in r.items(): print(k, f'n={len(v)} median change {np.nanmedian(v):.2f} dB')
