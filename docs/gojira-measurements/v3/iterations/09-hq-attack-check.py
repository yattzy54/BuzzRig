#!/usr/bin/env python3
"""09-hq-attack: cross-check on the signal, added AFTER the fixed rule proved ripple-sensitive on low notes.
Change-point = largest rise of mean energy (20 ms after vs 20 ms before), HF > 1 kHz and broadband.
Usage (WORKDIR as written by `09-hq-attack-all.py run`; V2RUN_DIR as there):
  09-hq-attack-check.py WORKDIR V2RUN_DIR list LIST.csv     steps and lags of the listed onsets
  09-hq-attack-check.py WORKDIR V2RUN_DIR inject            sensitivity on damaged real candidates
  09-hq-attack-check.py WORKDIR V2RUN_DIR burst             the A02 12.400 s re-touch"""
import sys, csv, math, importlib.util, statistics
from pathlib import Path

sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location('hqa', Path(__file__).resolve().with_name('09-hq-attack-all.py'))
hqa = importlib.util.module_from_spec(spec); spec.loader.exec_module(hqa)
W, V = Path(sys.argv[1]).resolve(), Path(sys.argv[2]) / 'raw/reference'
rg = hqa.load_regress(W)


def feats(case):
    return [rg.di_features(str(p)) for p in (W / f'{case}-in.wav', V / f'{case}.wav', W / f'{case}.wav')]


def e(x, a, b):
    return 10 * math.log10(sum(10 ** (v / 10) for v in x[a:b]) / (b - a))


def cp(x, o):
    """(step dB, time ms) of the largest energy step in [o-20, o+50)."""
    return max((e(x, t, t + 20) - e(x, t - 20, t), t) for t in range(o - 20, o + 50))


def listing(path):
    print('case t_s | HF step in/ref/cand | HF lag ref/cand ms | BB step in/ref/cand')
    for r in csv.DictReader(open(path)):
        o, fs = int(r['t_ms']), feats(r['case'])
        h, b = [cp(f['hf_db'], o) for f in fs], [cp(f['bb_db'], o) for f in fs]
        print(f"{r['case']} {o / 1000:.3f} | {h[0][0]:.1f} {h[1][0]:.1f} {h[2][0]:.1f} | {h[1][1] - h[0][1]:+d} "
              f"{h[2][1] - h[0][1]:+d} | {b[0][0]:.1f} {b[1][0]:.1f} {b[2][0]:.1f}")


def inject():
    n = base = late = gone = 0
    lags = []
    for q in sorted(W.glob('tr_*.csv')):
        hi, hr, hc = (f['hf_db'] for f in feats(q.stem))
        for r in csv.DictReader(open(q)):
            o = int(r['t_ms'])
            si, ti = cp(hi, o)
            if si < 4: continue
            a, b, floor, tr = o - 15, o + 70, hc[o - 16], cp(hr, o)[1]
            def bad(x):
                s, t = cp(x, o)
                return s < si / 2 or (t - ti > hqa.LATE_MS and t - tr > hqa.SLOWER_MS)
            n += 1
            lags.append(cp(hc, o)[1] - ti)
            base += bad(hc)
            late += bad(hc[:a] + [floor] * 10 + hc[a:b - 10] + hc[b:])
            gone += bad(hc[:a] + [floor - .05 * i for i in range(b - a)] + hc[b:])
    print(f'attacks with input HF step >= 4 dB: {n}; cand HF lag median {statistics.median(lags)} ms, '
          f'> {hqa.LATE_MS:g} ms: {sum(v > hqa.LATE_MS for v in lags)}')
    print(f'flagged: undamaged {base}, delayed 10 ms {late}, attack removed {gone}')


def burst():
    for case in ('tr_m12_A02', 'tr_m05_A02', 'tr_p07_A02'):
        for name, f in zip(('in', 'ref', 'cand'), feats(case)):
            for k in ('hf_db', 'bb_db'):
                x = f[k]
                low, high = min(x[12388:12401]), max(x[12398:12415])
                print(f'{case} {name:4s} {k} file_max {max(x):.1f} trough {low:.1f} burst {high:.1f} step {high - low:.1f}'
                      f' | 12420-12440 {e(x, 12420, 12440):.1f} | 12440-12500 {e(x, 12440, 12500):.1f}')


{'list': lambda: listing(sys.argv[4]), 'inject': inject, 'burst': burst}[sys.argv[3]]()
