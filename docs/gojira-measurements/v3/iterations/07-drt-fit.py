#!/usr/bin/env python3
"""07-drt-filter fit. Usage (repo root): python3 -I 07-drt-fit.py REF_DIR [HOLD_DIR]
Reference DRT S4 curves (archive S4Drive FR, 1/6-oct 65 Hz-8 kHz) at Filter positions; fits a 1st-order low-pass
fc per position (offset free) and prints fc, fit rms. Training = 0/.25/.5/.75/1, hold-out = HOLD_DIR."""
import importlib.util, math, statistics, sys
from pathlib import Path
REG = Path('docs/archive/regression/regress.py').resolve()
args = sys.argv[1:]; sys.argv = [str(REG)]
spec = importlib.util.spec_from_file_location('regress', REG)
m = importlib.util.module_from_spec(spec); sys.modules['regress'] = m; spec.loader.exec_module(m)
A = m.A; LEAD = 72000

def fr(l):
    F, IN = m._s4_input(); rows = m._s4_split(m._s4_power(l), F); bins = {}
    for (f, ef, *_), ie in zip(rows, IN):
        if 65 <= f <= 8000 and ef > 0 and ie[1] > 0:
            bins.setdefault(round(6 * math.log2(f / 65)), []).append(10 * math.log10(ef / ie[1]))
    return {b: statistics.median(v) for b, v in bins.items()}

def lp1(f, fc): return -10 * math.log10(1 + (f / fc) ** 2)

def fit(c):
    best = None
    for i in range(0, 4000):
        fc = 200 * 10 ** (i / 1000)  # 200 Hz .. 400 kHz
        d = [c[b] - lp1(65 * 2 ** (b / 6), fc) for b in c]
        off = statistics.median(d); rms = math.sqrt(sum((x - off) ** 2 for x in d) / len(d))
        if best is None or rms < best[1]: best = (fc, rms, off)
    return best

if __name__ == '__main__':
    for d, ts in ((Path(args[0]), (0, .25, .5, .75, 1)), (Path(args[1]) if len(args) > 1 else None, (.125, .375, .625, .875))):
        if d is None: continue
        for t in ts:
            p = d / f'tone_21_{t:g}_S4_-18_r1.wav'
            if not p.exists(): continue
            c = fr(A.decode(p)[0][LEAD:]); fc, rms, off = fit(c)
            print(f'pos {t:g}\tfc {fc:8.0f} Hz\tfit_rms {rms:.2f} dB\toff {off:+.2f}')
