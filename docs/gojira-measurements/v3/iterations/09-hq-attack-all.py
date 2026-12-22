#!/usr/bin/env python3
"""09-hq-attack: acceptance and signal classification of onsets for HQ (Ultra, formant 35), A01-A06 x -12/-5/+7.
Usage: 09-hq-attack-all.py run WORKDIR PITCH_CLI V2RUN_DIR CASE...   -> WORKDIR/<case>.csv (cases may run in parallel)
       09-hq-attack-all.py sum WORKDIR                              -> counts, non-accepted and slower pairs
V2RUN_DIR holds plan.csv and raw/reference/ (local files, docs/archive/v2/runs/2026-12-19-v2)."""
import sys, os, subprocess, importlib.util, csv, hashlib, statistics
from pathlib import Path

REG = Path(__file__).resolve().parents[4] / 'docs/archive/regression'
WEAK_DB, DEFICIT_DB, LATE_MS, SLOWER_MS = 6.0, 6.0, 8.0, 2.0
COLS = ('case t_ms key ref_std cand_std ref_ext cand_ext in_rise ref_rise cand_rise front_in front_ref front_cand '
        'lag_ref lag_cand def_ref def_cand cls').split()


def load_regress(work):
    """regress.py analysers; all build products and caches go to WORKDIR."""
    work = Path(work); work.mkdir(parents=True, exist_ok=True)
    os.environ['REGRESS_SCRATCH'] = str(work)
    lib = work / 'gojira-analysis.dylib'
    if not lib.exists():
        tmp = work / f'fft-{os.getpid()}.part'
        subprocess.run(['c++', '-O2', '-std=c++17', '-shared', '-fPIC', '-o', str(tmp), str(REG.parent / 'analysis_fft.cpp')], check=True)
        tmp.rename(lib)
    os.environ['GOJIRA_FFT_LIB'] = str(lib)
    sys.dont_write_bytecode = True
    sys.path.insert(0, str(REG))
    spec = importlib.util.spec_from_file_location('regress', REG / 'regress.py')
    rg = importlib.util.module_from_spec(spec); spec.loader.exec_module(rg); rg.di_lib()
    return rg


def attack(x, o, lo, hi):
    """(max rise in dB, t* of that rise) within [o+lo, o+hi]."""
    ts = range(max(o + lo, 10), min(o + hi, len(x) - 11))
    return max(((x[t] - min(x[t - 10:t]), t) for t in ts), default=(0.0, o))


def front(x, t):
    """Upward crossing (ms, interpolated) of the mid level of the rise that ends at t."""
    base, top = min(x[t - 10:t]), max(x[t:t + 10])
    thr = 0.5 * (base + top)
    k = min(range(t - 10, t), key=lambda i: x[i])
    for i in range(k + 1, t + 10):
        if x[i] >= thr > x[i - 1]:
            return i - 1 + (thr - x[i - 1]) / (x[i] - x[i - 1])
    return None


def measure(bi, br, bc, o):
    """Signal measurements of one onset on broadband envelopes: input, reference (may be None), candidate."""
    ri, ti = attack(bi, o, -2, 20)
    need = max(3.0, min(6.0, ri / 2))
    pin = max(bi[o:o + 30])
    m = {'in_rise': ri, 'front_in': front(bi, ti)}
    for tag, x in (('ref', br), ('cand', bc)):
        rise, t = attack(x, o, -15, 45) if x is not None else (0.0, o)
        f = front(x, t) if x is not None and rise >= need else None
        m[tag + '_rise'] = rise
        m['front_' + tag] = f
        m['lag_' + tag] = None if f is None or m['front_in'] is None else f - m['front_in']
        m['g_' + tag] = None if x is None else max(x[max(o - 15, 0):o + 45]) - pin
    return m


def classify(m):
    """The rule fixed before the run; m needs def_cand, def_ref (dB), in_rise, lag_cand, lag_ref."""
    if m['def_cand'] > DEFICIT_DB and m['def_cand'] - (m['def_ref'] or 0.0) > DEFICIT_DB:
        return 'defect/level'
    if m['in_rise'] < WEAK_DB:
        return 'weak contrast'
    if m['lag_cand'] is None:
        return 'weak contrast' if m['lag_ref'] is None else 'defect/missing'
    if m['lag_cand'] > LATE_MS and (m['lag_ref'] is None or m['lag_cand'] - m['lag_ref'] > SLOWER_MS):
        return 'defect/late'
    return 'window'


def run_case(rg, work, cli, v2, row):
    case, src = row[0], Path(row[2])
    st = {'m12': -12, 'm05': -5, 'p07': 7}[case.split('_')[1]]
    inp = rg.to_float_wav(src, work / f'{case}-in.wav')
    out = work / f'{case}.wav'
    ref = v2 / f'raw/reference/{case}.wav'
    subprocess.run([cli, str(inp), str(out), str(st), 'ultra', '35', '100', '0'], check=True, capture_output=True)
    for p in (src, ref, out):
        print('sha256', hashlib.sha256(p.read_bytes()).hexdigest(), p)
    fi, fr, fc = (rg.di_features(str(p)) for p in (inp, ref, out))
    n = min(len(fi['hf_db']), len(fr['hf_db']), len(fc['hf_db']))
    key = 'hf_db' if len(rg.di_onsets(fi['hf_db'][:n])) >= 3 else 'bb_db'
    rows = []
    for o in rg.di_onsets(fi[key][:n]):
        r = measure(fi['bb_db'][:n], fr['bb_db'][:n], fc['bb_db'][:n], o)
        r.update(case=case, t_ms=o, key=key)
        for tag, lo in (('std', -2), ('ext', -12)):
            rg.DI_LAG_MIN = lo
            r['ref_' + tag] = rg.attack_delay(fi[key], fr[key], o)[0]
            r['cand_' + tag] = rg.attack_delay(fi[key], fc[key], o)[0]
        rows.append(r)
    base = [r for r in rows if r['cand_std'] is not None] or rows
    for tag in ('ref', 'cand'):
        med = statistics.median(r['g_' + tag] for r in base)
        for r in rows:
            r['def_' + tag] = med - r['g_' + tag]
    with open(work / f'{case}.csv', 'w', newline='') as f:
        w = csv.writer(f); w.writerow(COLS)
        for r in rows:
            r['cls'] = classify(r)
            w.writerow(['' if r[c] is None else f'{r[c]:.2f}' if isinstance(r[c], float) else r[c] for c in COLS])
    print(case, 'onsets', len(rows))


def summary(work):
    rows = [r for p in sorted(work.glob('tr_*.csv')) for r in csv.DictReader(open(p))]
    num = lambda r, k: float(r[k]) if r[k] else None
    acc = [r for r in rows if r['cand_std']]
    miss = [r for r in rows if not r['cand_std']]
    pairs = [(num(r, 'cand_std') - num(r, 'ref_std'), r) for r in acc if r['ref_std']]
    print('cases', len({r['case'] for r in rows}), 'onsets', len(rows), 'accepted_std', len(acc),
          'accepted_ext', sum(bool(r['cand_ext']) for r in rows), 'ref_accepted_std', sum(bool(r['ref_std']) for r in rows))
    print('pairs', len(pairs), 'median_cand-ref_ms %.3f' % statistics.median(d for d, _ in pairs),
          'slower_than_%g_ms' % SLOWER_MS, sum(d > SLOWER_MS for d, _ in pairs))
    for name, group in (('non-accepted', miss), ('accepted', acc)):
        cls = [r['cls'] for r in group]
        print(name, len(group), {c: cls.count(c) for c in sorted(set(cls))},
              'also in ext window:', sum(bool(r['cand_ext']) for r in group))
    for name, group in (('nonaccepted', miss), ('flagged-accepted', [r for r in acc if r['cls'].startswith('defect')]),
                        ('slower', [r for d, r in sorted(pairs, key=lambda p: -p[0]) if d > SLOWER_MS])):
        with open(work / f'{name}.csv', 'w', newline='') as f:
            w = csv.DictWriter(f, COLS); w.writeheader(); w.writerows(group)
        print(f'--- {name} ({len(group)})')
        print(' '.join(COLS))
        for r in group:
            print(' '.join(r[c] or '-' for c in COLS))


if __name__ == '__main__':
    work = Path(sys.argv[2]).resolve()
    if sys.argv[1] == 'sum':
        summary(work)
    else:
        cli, v2 = sys.argv[3], Path(sys.argv[4])
        rg = load_regress(work)
        plan = {r[0]: r for r in csv.reader(open(v2 / 'plan.csv'))}
        for c in sys.argv[5:]:
            run_case(rg, work, cli, v2, plan[c])
