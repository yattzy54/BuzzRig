#!/usr/bin/env python3
"""15-core: real DI through the Radio/Lo-Fi core (buzzrig_radio_test --render). usage: 15-core-di.py <test-bin> <workdir>"""
import math, subprocess, sys, importlib.util, os
spec = importlib.util.spec_from_file_location('m', os.path.join(os.path.dirname(__file__), '15-core-measure.py'))
m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m)
T, D = sys.argv[1], sys.argv[2]
IN = 'docs/archive/v2/ab-verification/work/in'
cases = {'default': [], 'tube100_open': ['mode=0', 'drive=100', 'mono=0', 'noise=2', 'low=80', 'high=8000'],
         'trans60': ['mode=1', 'drive=60', 'mono=0'], 'tel100_cross': ['mode=2', 'drive=100', 'low=1500', 'high=1000'],
         'mix50': ['mix=50'], 'bypass': ['bypass=1']}
def stats(l, r):
    n = len(l); e = sum(v * v for v in l) / n; pk = max(max(abs(v) for v in l), max(abs(v) for v in r))
    return round(20 * math.log10(math.sqrt(e) + 1e-12), 1), round(20 * math.log10(pk + 1e-12), 1)
for di in ('DI_A02', 'DI_B02'):
    sr, L, R = m.read_wav(f'{IN}/{di}.wav'); print(di, sr, round(len(L) / sr, 1), 's in rms/peak', stats(L, R))
    for name, args in cases.items():
        out = f'{D}/{di}_{name}.wav'
        subprocess.run([T, '--render', f'{IN}/{di}.wav', out] + args, check=True)
        s2, l2, r2 = m.read_wav(out)
        fin = all(math.isfinite(v) for v in l2) and all(math.isfinite(v) for v in r2)
        eq = sum(1 for a, b in zip(l2, r2) if a == b) / len(l2)
        extra = ' bit-exact dry=%s' % (list(l2) == list(L)) if name == 'bypass' else ''
        print(f'  {name:13s} rms/peak {stats(l2, r2)} finite={fin} L==R {eq:.2f}{extra}')
