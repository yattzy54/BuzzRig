# 00d-tc09 tail: F0 decay and gain recovery to -1 dB, BuzzRig (Legacy/Advanced) vs Thall.
# Definitions, windows, validity and targets are printed by `defs` and were fixed before the run.
# usage: uv run --with numpy --with scipy python 00d-tc09-tail.py CMD ...   (all paths are arguments)
#   defs
#   synth
#   render  --arch DIR --di DIR --renderer BIN --out DIR --series low,A01 --engines thall,legacy,adv --repeats 5
#   measure --arch DIR --di DIR --out DIR --series low,A01
#   summary --out DIR
#   level   --out DIR    (depth and recovery vs the level of the hit)
# --arch: a COPY of the parts of docs/archive that are needed (inputs, thall_host, cached Thall renders in
# thall-chug-tc09/work); it is only read. --di: folder with the independent DI_*.wav. --out: renders and CSV.
import argparse, csv, hashlib, math, subprocess as sp, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import numpy as np
from scipy import signal

SR = 48000
POS = (25, 50, 75, 100)
DI_NAMES = ('A01', 'A02', 'A03', 'A04', 'A06', 'B01', 'B02')
F0_WIN = (0.3, 1.8)
SEGS = ((0.1, 0.3), (0.3, 0.6), (0.6, 1.2), (1.2, 1.8))
G_WIN, G_HOP = 480, 48
FLOOR_DB, RESID_MAX, THR_DB, CUT_DB, HOLD = -70.0, 0.2, -1.0, -3.0, 20

DEFS_TEXT = """(a) F0: max |Hann DFT| within +-3 % of f0 (step 0.15 %), window onset+0.3..1.8 s, cut at next onset-10 ms.
    dF0 = F0(c)-F0(0 of the same engine); err = dF0(BuzzRig)-dF0(Thall). Valid: window >= 0.4 s, F0(0 %) > -60 dBFS,
    DI: f0 from dry, periodicity >= 0.8. Targets: |err| <= 2 dB per case (TC-05/06); M1 median <= 1 dB, p95 <= 3 dB.
    Segments 0.1-0.3, 0.3-0.6, 0.6-1.2, 1.2-1.8 s are descriptive only.
(b) G(t): least squares, 10 ms windows, hop 1 ms. Thall/Legacy: y = G*LP2(u) - HP2(u), 226 Hz (Legacy u = input after
    its 2-20 Hz HPF). Advanced: y = x0 - (1-G)*BP145(x0). Valid window: band > -70 dBFS, residual <= 0.2 of band.
    T1 = onset -> start of the first 20 ms run of G >= -1 dB after the deepest cut of the first 100 ms (needs <= -3 dB).
    Censored: no run before the next onset. Proposed (not in the spec) target: median |dT1| <= 20 ms, p95 <= 60 ms.
    Cross-check without a model: 20-120 Hz level (c - 0 %) in 20 ms windows, same rule.
p95 = ceil(.95 N)-th sorted value."""


# ---------- wav ----------
def read_wav(path):
    d = Path(path).read_bytes()
    pos, data = 12, None
    while pos + 8 <= len(d):
        cid = d[pos:pos + 4]; sz = int.from_bytes(d[pos + 4:pos + 8], 'little')
        if cid == b'fmt ':
            af = int.from_bytes(d[pos + 8:pos + 10], 'little'); ch = int.from_bytes(d[pos + 10:pos + 12], 'little')
            sr = int.from_bytes(d[pos + 12:pos + 16], 'little'); bits = int.from_bytes(d[pos + 22:pos + 24], 'little')
        elif cid == b'data':
            data = d[pos + 8:pos + 8 + sz]
        pos += 8 + sz + (sz & 1)
    assert sr == SR
    if bits == 32 and af in (3, 0xFFFE):
        x = np.frombuffer(data, '<f4').astype(float)
    elif bits == 24:
        u = np.frombuffer(data, np.uint8).reshape(-1, 3).astype(np.int32)
        v = u[:, 0] | (u[:, 1] << 8) | (u[:, 2] << 16)
        x = np.where(v >= 1 << 23, v - (1 << 24), v) / 8388608.0
    elif bits == 16:
        x = np.frombuffer(data, '<i2') / 32768.0
    else:
        raise ValueError((af, bits))
    return x.reshape(-1, ch)[:, 0]


# ---------- filters ----------
def lp1(x, fc):
    g = math.tan(math.pi * fc / SR); G = g / (1 + g)
    return signal.lfilter([G, G], [1, 2 * G - 1], x)


def lp2_hp2(u, fc=226.0):
    a = lp1(u, fc); h = u - a
    return lp1(a, fc), h - lp1(h, fc)


def svf_coefs(fc, q):
    g = math.tan(math.pi * fc / SR); k = 1 / q; den = 1 + k * g + g * g
    return g, k, den, [1, 2 * (g * g - 1) / den, (1 - k * g + g * g) / den]


def legacy_u(x, c):
    mix = c / 100
    g, k, den, a = svf_coefs(2 + 18 * max(0, (mix - .1) / .9), .78)
    hp = signal.lfilter([1 / den, -2 / den, 1 / den], a, x)
    return x + min(1, mix / .1) * (hp - x)


def bp145(x):
    g, k, den, a = svf_coefs(145.0, 1.4)
    return signal.lfilter([k * g / den, 0, -k * g / den], a, x)


# ---------- (b) gain and recovery ----------
def wsum(v):
    c = np.concatenate(([0.0], np.cumsum(v)))
    s = np.arange(0, len(v) - G_WIN + 1, G_HOP)
    return c[s + G_WIN] - c[s]


def gain_trace(engine, y, x0, c):
    """G per hop (window centre = i*G_HOP + G_WIN/2), validity, residual ratio. x0 = own 0 % output (= input if Legacy/Thall)."""
    if engine == 'adv':
        band = bp145(x0); t = y - x0 + band
    else:
        band, hp = lp2_hp2(legacy_u(x0, c) if engine == 'legacy' else x0)
        t = y + hp
    bb, tb, tt = wsum(band * band), wsum(t * band), wsum(t * t)
    bb = np.maximum(bb, 1e-30)
    G = tb / bb
    res = np.sqrt(np.maximum(tt - G * tb, 0) / bb)
    valid = (10 * np.log10(bb / G_WIN) > FLOOR_DB) & (res <= RESID_MAX)
    return 20 * np.log10(np.maximum(G, 1e-4)), valid


def recovery(gdb, valid, onset, end):
    """-> (status, T1 ms or None, min G dB). status: ok, nocut, censored, silent."""
    ctr = lambda s: max(0, int(math.ceil((s - G_WIN / 2) / G_HOP)))
    a, z = ctr(onset), min(ctr(end), len(gdb))
    first = [i for i in range(a, min(z, ctr(onset + 4800))) if valid[i]]
    if not first:
        return 'silent', None, None
    imin = min(first, key=lambda i: gdb[i])
    mn = float(gdb[imin])
    if mn > CUT_DB:
        return 'nocut', None, mn
    run = 0
    for i in range(imin, z):
        run = run + 1 if valid[i] and gdb[i] >= THR_DB else 0
        if run == HOLD:
            return 'ok', (((i - HOLD + 1) * G_HOP + G_WIN / 2) - onset) * 1000 / SR, mn
    return 'censored', None, mn


def sub_band(x):
    n = 1 << int(np.ceil(np.log2(len(x) + 8192)))
    f = np.fft.rfftfreq(n, 1 / SR)
    m = 1 / np.sqrt(1 + (20 / np.maximum(f, 1e-3)) ** 8) / np.sqrt(1 + (f / 120) ** 8)
    return np.fft.irfft(np.fft.rfft(x, n) * m, n)[:len(x)]


def model_free(yb, x0b, onset, end):
    """Cross-check: 20 ms windows of 20-120 Hz level difference; same cut/recovery rule, hop 5 ms."""
    d = []
    for p in range(onset, end - 960, 240):
        r = np.mean(x0b[p:p + 960] ** 2)
        d.append((p, 10 * math.log10(np.mean(yb[p:p + 960] ** 2) + 1e-20) - 10 * math.log10(r + 1e-20), r > 1e-7))
    first = [i for i, v in enumerate(d[:17]) if v[2]]
    if not first:
        return 'silent', None
    imin = min(first, key=lambda i: d[i][1])
    if d[imin][1] > CUT_DB:
        return 'nocut', None
    run = 0
    for i in range(imin, len(d)):
        run = run + 1 if d[i][2] and d[i][1] >= THR_DB else 0
        if run == 4:
            return 'ok', (d[i - 3][0] + 480 - onset) * 1000 / SR
    return 'censored', None


# ---------- (a) F0 ----------
def f0_level(x, f0, a, b):
    seg = x[a:b]; n = len(seg)
    w = 0.5 - 0.5 * np.cos(2 * np.pi * (np.arange(n) + .5) / n)
    t = np.arange(n) / SR
    z = seg * w
    fs = f0 * np.arange(0.97, 1.03 + 1e-9, 0.0015)
    step = np.exp(-2j * np.pi * fs[0] * t)
    mul = np.exp(-2j * np.pi * (fs[1] - fs[0]) * t)
    best = 0.0
    for _ in fs:
        best = max(best, abs(np.dot(z, step))); step = step * mul
    return 20 * math.log10(2 * best / w.sum() + 1e-20)


def estimate_f0(x, a, b):
    seg = x[a:b] - np.mean(x[a:b]); n = len(seg)
    S = np.fft.rfft(seg, 2 * n); ac = np.fft.irfft(np.abs(S) ** 2)[:1500]
    e = np.concatenate(([0.0], np.cumsum(seg ** 2)))
    lags = np.arange(120, 1400)
    nac = ac[lags] / np.sqrt(np.maximum(e[n - lags] * (e[n] - e[lags]), 1e-30))
    top = nac.max()
    for i in range(1, len(lags) - 1):
        if nac[i] >= .9 * top and nac[i] >= nac[i - 1] and nac[i] >= nac[i + 1]:
            y0, y1, y2 = nac[i - 1], nac[i], nac[i + 1]
            d = .5 * (y0 - y2) / (y0 - 2 * y1 + y2 - 1e-30)
            return SR / (lags[i] + d), float(y1)
    return 0.0, 0.0


# ---------- series ----------
def onsets(x):
    """measure.onsets rule (800-6000 Hz, 10 ms env / 5 ms hop) over a whole file."""
    sos = signal.butter(4, [800, 6000], btype='band', fs=SR, output='sos')
    y = signal.sosfilt(sos, x)
    env = [math.sqrt(np.mean(y[p:p + 480] ** 2)) for p in range(0, len(y) - 480, 240)]
    thr = max(.001, sorted(env)[len(env) * 3 // 4] * .35)
    hits = []
    for i in range(2, len(env) - 1):
        p = i * 240
        if env[i] > thr and env[i] > 1.65 * max(env[i - 2:i]) and (not hits or p - hits[-1] >= int(.045 * SR)):
            hits.append(p)
    return [(f'n{i:03d}', p, hits[i + 1] if i + 1 < len(hits) else len(x)) for i, p in enumerate(hits)]


def source(series, args):
    """-> (input path, events [(name, start, end)], f0 by event name or None)."""
    arch = Path(args.arch)
    if series in DI_NAMES:
        p = Path(args.di) / f'DI_{series}.wav'
        return p, onsets(read_wav(p)), None
    if series in ('low', 'nat'):
        t = arch / 'thall-chug-tc05/inputs'
        p = t / ('tc05_chug_in.wav' if series == 'low' else 'tc05_natural.wav')
        rows = list(csv.DictReader(open(t / ('chug_slots.csv' if series == 'low' else 'natural_slots.csv'))))
        n = 2 * SR if series == 'low' else 3 * SR
        ev = [(r['slot'], int(float(r['start_s']) * SR), int(float(r['start_s']) * SR) + n)
              for r in rows if series == 'low' or r['slot'].startswith('nat_')]
        return p, ev, {r['slot']: float(r.get('f0') or r.get('f0_hz')) for r in rows}
    if series == 'di':  # TC-02 segments, the event list of accept.py (measure.onsets, needs ffmpeg)
        sys.path.insert(0, str(arch / 'thall-chug-tc06'))
        sys.dont_write_bytecode = True
        import measure
        p = arch / 'thall-chug/inputs/tc02_di.wav'
        return p, measure.onsets(p), None
    assert series == 'tempo'
    p = arch / 'thall-chug-tc06/tempo.wav'
    ev, pos = [], 0
    for bpm in (120, 180, 240):
        for level in (-30, -18):
            pos += int(.3 * SR); interval = round(SR * 15 / bpm)
            for i in range(8):
                n = interval if i != 7 else int(.3 * SR)
                ev.append((f'{bpm}bpm_{level}_{i}', pos, pos + n)); pos += n
    return p, ev, None


# ---------- render ----------
def run_thall(args, x, c):
    data = bytes(49152 * 4) + x.astype('<f4').tobytes() + bytes((2048 + (-len(x)) % 2048) * 4)
    y = sp.run([str(Path(args.arch) / 'thall-chug-tc09/thall_host'), str(c / 100), '0.5'], input=data,
               stdout=sp.PIPE, stderr=sp.DEVNULL, check=True).stdout
    y = np.frombuffer(y, '<f4')[49152 + 11:49152 + 11 + len(x)]
    assert len(y) == len(x)
    if c == 0:
        assert np.array_equal(y, x.astype('<f4'))
    return y


def run_buzz(args, engine, src, c):
    with tempfile.TemporaryDirectory() as td:
        out = Path(td) / 'o.wav'
        sets = ['--set', f'chug={c}'] if engine == 'legacy' else ['--set', 'chugAdv_engine=1', '--set', f'chugAdv_chug={c}']
        sp.run([args.renderer, '--all-off', '--in', str(src), '--out', str(out), '--quiet', '--compensate-latency', *sets],
               check=True, stdout=sp.DEVNULL)
        return read_wav(out).astype('<f4')


def cmd_render(args):
    out = Path(args.out)
    for series in args.series.split(','):
        src, _, _ = source(series, args)
        x = read_wav(src)

        def job(j):
            eng, c, rep = j
            y = run_thall(args, x, c) if eng == 'thall' else run_buzz(args, eng, src, c)
            return eng, c, rep, hashlib.sha256(y.tobytes()).hexdigest(), y

        jobs = [(e, c, r) for e in args.engines.split(',') for c in (0,) + POS for r in range(args.repeats)]
        first, hashes = {}, []
        with ThreadPoolExecutor(3) as ex:
            for eng, c, rep, h, y in ex.map(job, jobs):
                hashes.append((series, eng, c, rep, h))
                if rep == 0:
                    (out / eng).mkdir(parents=True, exist_ok=True)
                    np.save(out / eng / f'{series}_c{c:03d}.npy', y)
                    first[(eng, c)] = h
        with open(out / f'hashes_{series}_{args.engines.replace(",", "-")}.csv', 'w', newline='') as f:
            w = csv.writer(f); w.writerow(['series', 'engine', 'chug', 'repeat', 'sha256']); w.writerows(hashes)
        diff = sum(h != first[(e, c)] for _, e, c, _, h in hashes)
        print(f'{series} {args.engines}: {len(jobs)} renders, {args.repeats} repeats, differing from repeat 1: {diff}')
        if 'thall' in args.engines:
            for c in (0,) + POS:
                p = Path(args.arch) / f'thall-chug-tc09/work/thall_{series}_c{c:03d}.wav'
                if p.exists():
                    d = np.max(np.abs(read_wav(p)[:len(x)] - first_array(out, 'thall', series, c)))
                    print(f'  thall {series} c{c}: max|fresh - cache| = {d:.2e}')


def first_array(out, eng, series, c):
    return np.load(Path(out) / eng / f'{series}_c{c:03d}.npy').astype(float)


def load(args, eng, series, c):
    p = Path(args.out) / eng / f'{series}_c{c:03d}.npy'
    if p.exists():
        return np.load(p).astype(float)
    assert eng == 'thall'
    return read_wav(Path(args.arch) / f'thall-chug-tc09/work/thall_{series}_c{c:03d}.wav')


# ---------- measure ----------
def cmd_measure(args):
    for series in args.series.split(','):
        src, events, f0s = source(series, args)
        dry = read_wav(src)
        X = {(e, c): load(args, e, series, c)[:len(dry)] for e in ('thall', 'legacy', 'adv') for c in (0,) + POS}
        det = dry - lp1(dry, 837.4); det = det - lp1(det, 837.4)   # ChugShaper detector high-pass
        hit = {(n, s): 20 * math.log10(np.max(np.abs(det[max(0, s - 240):s + 960])) + 1e-12) for n, s, e in events}
        # hit level over the background of the same band just before it (-50..-5 ms)
        prom = {(n, s): hit[(n, s)] - 10 * math.log10(np.mean(det[max(0, s - 2400):max(1, s - 240)] ** 2) + 1e-24) for n, s, e in events}
        rec, dec = [], []
        for eng in ('thall', 'legacy', 'adv'):
            x0 = X[(eng, 0)]; x0b = sub_band(x0)
            for c in POS:
                g, v = gain_trace(eng, X[(eng, c)], x0, c)
                yb = sub_band(X[(eng, c)])
                for n, s, e in events:
                    st, t1, mn = recovery(g, v, s, e)
                    mf, mft = model_free(yb, x0b, s, e)
                    rec.append([series, eng, c, n, s, e, st, '' if t1 is None else round(t1, 1),
                                '' if mn is None else round(mn, 2), mf, '' if mft is None else round(mft, 1), round(hit[(n, s)], 2), round(prom[(n, s)], 2)])
        if series not in ('di', 'tempo', 'nat'):
            for n, s, e in events:
                a = s + int(F0_WIN[0] * SR); b = min(s + int(F0_WIN[1] * SR), e - 480, len(dry))
                if b - a < int(.4 * SR):
                    dec.append([series, n, s, 0, 'short'] + [''] * (3 + 4)); continue
                if f0s:
                    f0 = f0s[n]
                else:
                    f0, per = estimate_f0(dry, a, b)
                    if per < .8:
                        dec.append([series, n, s, 0, 'aperiodic'] + [''] * (3 + 4)); continue
                wins = [(a, b)] + [(s + int(p * SR), s + int(q * SR)) for p, q in SEGS]
                wins = [(p, q) if q <= min(e - 480, len(dry)) else None for p, q in wins[1:]]
                wins = [(a, b)] + wins
                zero = {eng: [None if w is None else f0_level(X[(eng, 0)], f0, *w) for w in wins] for eng in ('thall', 'legacy', 'adv')}
                for c in POS:
                    d = {eng: [None if w is None else f0_level(X[(eng, c)], f0, *w) - zero[eng][i] for i, w in enumerate(wins)]
                         for eng in ('thall', 'legacy', 'adv')}
                    for eng in ('legacy', 'adv'):
                        floor = 'ok' if min(zero['thall'][0], zero[eng][0]) > -60 else 'floor'
                        dec.append([series, n, s, c, floor, eng, round(d['thall'][0], 3), round(d[eng][0], 3)] +
                                   ['' if wins[i] is None else round(d[eng][i] - d['thall'][i], 3) for i in range(1, 5)])
        with open(Path(args.out) / f'rec_{series}.csv', 'w', newline='') as f:
            w = csv.writer(f)
            w.writerow(['series', 'engine', 'chug', 'event', 'start', 'end', 'status', 't1_ms', 'min_g_db', 'mf_status', 'mf_t1_ms', 'hit_db', 'prom_db'])
            w.writerows(rec)
        with open(Path(args.out) / f'dec_{series}.csv', 'w', newline='') as f:
            w = csv.writer(f)
            w.writerow(['series', 'event', 'start', 'chug', 'status', 'engine', 'thall_d_db', 'buzz_d_db',
                        'seg1_err', 'seg2_err', 'seg3_err', 'seg4_err'])
            w.writerows(dec)
        print(series, 'events', len(events), 'rec rows', len(rec), 'dec rows', len(dec))


# ---------- summary ----------
def q(v, p):
    v = sorted(v)
    return v[max(0, math.ceil(p * len(v)) - 1)]


def group(series):
    return 'indep' if series in DI_NAMES else series


def cmd_summary(args):
    out = Path(args.out)
    dec = [r for p in sorted(out.glob('dec_*.csv')) for r in csv.DictReader(open(p))]
    rec = [r for p in sorted(out.glob('rec_*.csv')) for r in csv.DictReader(open(p))]
    print('== (a) F0 decay, window 0.3-1.8 s: err = BuzzRig - Thall, dB')
    for grp in ('low', 'indep'):
        rows = [r for r in dec if group(r['series']) == grp]
        ex = {s: len({(r['series'], r['event']) for r in rows if r['status'] == s}) for s in ('short', 'aperiodic', 'floor')}
        print(f'-- {grp}: excluded events {ex}')
        for eng in ('legacy', 'adv'):
            for c in POS + ('all',):
                s = [r for r in rows if r['status'] == 'ok' and r['engine'] == eng and (c == 'all' or r['chug'] == str(c))]
                if not s:
                    continue
                th = [float(r['thall_d_db']) for r in s]; bz = [float(r['buzz_d_db']) for r in s]
                e = [b - t for t, b in zip(th, bz)]; a = [abs(v) for v in e]
                print(f'  {eng:6s} chug {c!s:>3}: N={len(a):3d} thall dF0 med {np.median(th):6.2f} buzz {np.median(bz):6.2f} | '
                      f'|err| median {np.median(a):5.2f} p95 {q(a, .95):6.2f} max {max(a):6.2f} signed med {np.median(e):+5.2f} '
                      f'misses>2dB {sum(v > 2 for v in a)}')
            for i, name in enumerate(('0.1-0.3', '0.3-0.6', '0.6-1.2', '1.2-1.8'), 1):
                a = [abs(float(r[f'seg{i}_err'])) for r in rows if r['status'] == 'ok' and r['engine'] == eng and r[f'seg{i}_err']]
                if a:
                    print(f'     segment {name}: N={len(a)} median {np.median(a):.2f} p95 {q(a, .95):.2f} >2dB {sum(v > 2 for v in a)}')
    for label, sk, tk in (('gain G(t)', 'status', 't1_ms'), ('cross-check 20-120 Hz', 'mf_status', 'mf_t1_ms')):
        print(f'== (b) recovery to -1 dB, {label}, ms (Chug 25-100 pooled unless stated)')
        key = lambda r: (r['series'], r['chug'], r['event'], r['start'])
        th = {key(r): r for r in rec if r['engine'] == 'thall'}
        for grp in ('di', 'tempo', 'low', 'nat', 'indep', 'all'):
            for eng in ('legacy', 'adv'):
                for c in POS + ('all',):
                    if c != 'all' and grp not in ('low', 'indep', 'all'):
                        continue
                    pr = [(th[key(r)], r) for r in rec if r['engine'] == eng and (grp == 'all' or group(r['series']) == grp)
                          and (c == 'all' or r['chug'] == str(c))]
                    if not pr:
                        continue
                    T = [float(t[tk]) for t, b in pr if t[sk] == 'ok']
                    B = [float(b[tk]) for t, b in pr if b[sk] == 'ok']
                    d = [float(b[tk]) - float(t[tk]) for t, b in pr if t[sk] == 'ok' and b[sk] == 'ok']
                    cnt = lambda i, s: sum(p[i][sk] == s for p in pr)
                    miss = sum((t[sk] == 'ok') != (b[sk] == 'ok') for t, b in pr)
                    f = lambda v: f'N={len(v):4d} med {np.median(v):6.1f} p95 {q(v, .95):6.1f}' if v else 'N=   0'
                    a = [abs(v) for v in d]
                    print(f'  {grp:5s} {eng:6s} c={c!s:>3} events {len(pr):4d}\n'
                          f'      thall {f(T)} nocut {cnt(0, "nocut")} censored {cnt(0, "censored")} silent {cnt(0, "silent")}\n'
                          f'      buzz  {f(B)} nocut {cnt(1, "nocut")} censored {cnt(1, "censored")} silent {cnt(1, "silent")}\n'
                          f'      pairs |dT1| {f(a)} signed med {np.median(d) if d else float("nan"):+.1f}; misses (one side only) {miss}')
    print('== minimum gain in the first 100 ms (valid events with a value), dB: median')
    for grp in ('low', 'indep', 'di', 'all'):
        for c in POS:
            line = []
            for eng in ('thall', 'legacy', 'adv'):
                v = [float(r['min_g_db']) for r in rec if r['engine'] == eng and r['min_g_db'] and r['chug'] == str(c)
                     and (grp == 'all' or group(r['series']) == grp)]
                if v:
                    line.append(f'{eng} {np.median(v):6.1f} (n={len(v)})')
            print(f'  {grp:5s} c={c:3d}: ' + ' | '.join(line))
    # level dependence of Thall vs BuzzRig on the synthetic TC-05 notes (-18 / -30 dBFS)
    print('== level dependence, low series, chug 100: median min G dB / median T1 ms (n ok)')
    for lv in ('_18', '_30'):
        for eng in ('thall', 'legacy', 'adv'):
            s = [r for r in rec if r['series'] == 'low' and r['engine'] == eng and r['chug'] == '100' and r['event'].endswith(lv)]
            g = [float(r['min_g_db']) for r in s if r['min_g_db']]; t = [float(r['t1_ms']) for r in s if r['t1_ms']]
            print(f'  {lv[1:]} dBFS {eng:6s}: minG {np.median(g) if g else float("nan"):6.1f} T1 {np.median(t) if t else float("nan"):6.1f} (ok {len(t)}/{len(s)}, '
                  f'censored {sum(r["status"] == "censored" for r in s)}, nocut {sum(r["status"] == "nocut" for r in s)})')


def cmd_level(args):
    """Does depth / recovery follow the level of the hit? Hit level = peak of the 837 Hz detector high-pass, -5..+20 ms."""
    rec = [r for p in sorted(Path(args.out).glob('rec_*.csv')) for r in csv.DictReader(open(p)) if r['series'] in DI_NAMES]
    key = lambda r: (r['series'], r['chug'], r['event'], r['start'])
    th = {key(r): r for r in rec if r['engine'] == 'thall'}
    bins = ((-99, -36), (-36, -30), (-30, -24), (-24, 99))
    print('== independent DI by hit level (dBFS): median min G dB (all valid), median T1 ms (ok), release slope = -minG/T1')
    for c in POS:
        for lo, hi in bins:
            line = []
            for eng in ('thall', 'legacy', 'adv'):
                s = [r for r in rec if r['engine'] == eng and r['chug'] == str(c) and lo <= float(r['hit_db']) < hi]
                g = [float(r['min_g_db']) for r in s if r['min_g_db']]
                ok = [(float(r['t1_ms']), float(r['min_g_db'])) for r in s if r['status'] == 'ok']
                if g:
                    line.append(f'{eng} minG {np.median(g):6.1f} T1 {np.median([a for a, _ in ok]) if ok else float("nan"):5.0f} (ok {len(ok)}) '
                                f'slope {np.median([-b / max(a, 1) for a, b in ok]) if ok else float("nan"):.2f}')
            n = sum(r['engine'] == 'thall' and r['chug'] == str(c) and lo <= float(r['hit_db']) < hi for r in rec)
            print(f'  c={c:3d} [{lo:4d},{hi:3d}) n={n:3d} ' + ' | '.join(line))
    print('== same, by rise over the background (hit level - band RMS 50..5 ms before), dB')
    for c in POS:
        for lo, hi in ((-99, 20), (20, 30), (30, 40), (40, 999)):
            line = []
            for eng in ('thall', 'legacy'):
                s = [r for r in rec if r['engine'] == eng and r['chug'] == str(c) and lo <= float(r['prom_db']) < hi]
                g = [float(r['min_g_db']) for r in s if r['min_g_db']]
                t1 = [float(r['t1_ms']) for r in s if r['status'] == 'ok']
                if g:
                    line.append(f'{eng} minG {np.median(g):6.1f} T1 {np.median(t1) if t1 else float("nan"):5.0f} (ok {len(t1)})')
            n = sum(r['engine'] == 'thall' and r['chug'] == str(c) and lo <= float(r['prom_db']) < hi for r in rec)
            print(f'  c={c:3d} [{lo:3d},{hi:3d}) n={n:3d} ' + ' | '.join(line))
    print('== can a simple law predict Thall depth? min(D, max(0, w0 + w1*hit + w2*rise)), least squares on DI_A*, tested on DI_B*: |min G - Thall| dB')
    for c in POS:
        D = 0.79806 * c
        data = [(r['series'][0], float(r['hit_db']), float(r['prom_db']), -float(th[key(r)]['min_g_db']), -float(r['min_g_db']))
                for r in rec if r['engine'] == 'legacy' and r['chug'] == str(c) and r['min_g_db'] and th[key(r)]['min_g_db']]
        tr = np.array([d[1:] for d in data if d[0] == 'A']); te = np.array([d[1:] for d in data if d[0] == 'B'])
        for name, cols in (('constant', []), ('level', [0]), ('rise', [1]), ('level+rise', [0, 1])):
            X = np.column_stack([np.ones(len(tr))] + [tr[:, i] for i in cols])
            w = np.linalg.lstsq(X, tr[:, 2], rcond=None)[0]
            pred = np.clip(np.column_stack([np.ones(len(te))] + [te[:, i] for i in cols]) @ w, 0, D)
            e = np.abs(pred - te[:, 2])
            print(f'  c={c:3d} {name:10s}: N={len(te)} median {np.median(e):5.1f} p95 {q(e, .95):5.1f}  w={np.round(w, 2).tolist()}')
        e = np.abs(te[:, 3] - te[:, 2])
        print(f'  c={c:3d} current    : N={len(te)} median {np.median(e):5.1f} p95 {q(e, .95):5.1f}')
    print('== normalized strength s = cut / full cut of the knob (Thall 0.798 dB/%, Advanced 0.12 dB/%), by rise over background')
    for c in POS:
        rows = [(r, th[key(r)]) for r in rec if r['engine'] == 'adv' and r['chug'] == str(c) and r['min_g_db'] and th[key(r)]['min_g_db']]
        v = [(r['series'][0], float(r['prom_db']), min(1, max(0, -float(t['min_g_db']) / (0.79806 * c))),
              min(1, max(0, -float(r['min_g_db']) / (0.12 * c)))) for r, t in rows]
        line = []
        for lo, hi in ((-99, 20), (20, 30), (30, 40), (40, 999)):
            b = [x for x in v if lo <= x[1] < hi]
            line.append(f'[{lo},{hi}) n={len(b)} thall {np.median([x[2] for x in b]):.2f} adv {np.median([x[3] for x in b]):.2f}')
        print(f'  c={c:3d} ' + ' | '.join(line))
        for half in ('A', 'B'):
            e = [abs(x[3] - x[2]) for x in v if x[0] == half]
            print(f'        |s_adv - s_thall| DI_{half}*: N={len(e)} median {np.median(e):.2f} p95 {q(e, .95):.2f}')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('cmd', choices=('defs', 'render', 'measure', 'summary', 'level'))
    ap.add_argument('--arch'); ap.add_argument('--di'); ap.add_argument('--renderer'); ap.add_argument('--out')
    ap.add_argument('--series'); ap.add_argument('--engines', default='thall,legacy,adv'); ap.add_argument('--repeats', type=int, default=1)
    args = ap.parse_args()
    if args.cmd == 'defs':
        print(DEFS_TEXT)
    else:
        {'render': cmd_render, 'measure': cmd_measure, 'summary': cmd_summary, 'level': cmd_level}[args.cmd](args)


if __name__ == '__main__':
    main()
