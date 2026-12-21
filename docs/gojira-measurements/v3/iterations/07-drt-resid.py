#!/usr/bin/env python3
"""07-drt-filter: per-1/6-oct deviation (ours - ref, offset removed) of DRT S4 curves. Usage (repo root): python3 -I 07-drt-resid.py OURS.wav REF.wav"""
import importlib.util, math, statistics, sys
from pathlib import Path
REG = Path('docs/archive/regression/regress.py').resolve(); a = sys.argv[1:]; sys.argv = [str(REG)]
spec = importlib.util.spec_from_file_location('regress', REG); m = importlib.util.module_from_spec(spec); sys.modules['regress'] = m; spec.loader.exec_module(m)
A = m.A
def fr(l):
    F, IN = m._s4_input(); rows = m._s4_split(m._s4_power(l), F); bins = {}
    for (f, ef, *_), ie in zip(rows, IN):
        if 65 <= f <= 8000 and ef > 0 and ie[1] > 0: bins.setdefault(round(6 * math.log2(f / 65)), []).append(10 * math.log10(ef / ie[1]))
    return {b: statistics.median(v) for b, v in bins.items()}
o = fr(A.decode(Path(a[0]))[0]); r = fr(A.decode(Path(a[1]))[0][72000:] if len(a) < 3 else A.decode(Path(a[1]))[0])
d = {b: o[b] - r[b] for b in o if b in r}; off = statistics.median(d.values())
print(' '.join(f'{65 * 2 ** (b / 6):.0f}:{d[b] - off:+.2f}' for b in sorted(d)[::2]))
