# 12-palm-eq-detect, step (b): user Sensitivity as a shift of the existing Threshold (Max GR 3 dB).
#   uv run --with numpy --with scipy python sens_sweep.py TESTBIN RENDERS OUT.json ST
# Sensitivity S dB = Threshold (11 - S). Dev set only; TESTBIN is buzzrig_palm_eq_test.
import json, os, subprocess, sys, tempfile
import numpy as np
from detect_common import *

THRESHOLDS = list(range(0, 23))

def measure(testbin, root, st, nm, thr, ref, tmp):
    subprocess.run([testbin, '--process', f'{root}/st{st}/{nm}.wav', tmp, f'thr={thr}'], check=True)
    y = band(load(tmp))
    if nm == 'DYN':
        return {cls: [20 * np.log10(np.linalg.norm(y[a * SR:b * SR]) / np.linalg.norm(ref[a * SR:b * SR]))]
                for cls, a, b in [('mute', 10, 12), ('open', 7, 10)]}
    out = {'mute': [], 'open': []}
    for s, c in events(nm):
        w = window(s)
        if c in out and w.stop <= len(ref):
            r = np.sqrt(np.mean(ref[w] ** 2))
            if r >= 1e-5:
                out[c].append(20 * np.log10(np.sqrt(np.mean(y[w] ** 2)) / r + 1e-12))
    return out

def main(testbin, root, out, st):
    res = {}
    with tempfile.TemporaryDirectory(dir=os.path.dirname(os.path.abspath(out))) as d:
        tmp = d + '/y.wav'
        for nm in DEV:
            ref = band(load(f'{root}/st{st}/{nm}.wav'))
            res[nm] = {t: measure(testbin, root, st, nm, t, ref, tmp) for t in THRESHOLDS}
    json.dump(res, open(out, 'w'))

    def ok(mute, opened):
        return ((not len(mute) or -4 <= np.median(mute) <= -2) and (not len(opened) or np.median(opened) > -1))

    def med(v):
        return '  -  ' if len(v) < 5 and len(v) != 1 else '%5.2f' % np.median(v)

    print(f'## transpose {st}: median mute / open, dB; Sensitivity = 11 - Threshold')
    groups = [(nm, [nm]) for nm in DEV] + [('dev DI pooled', DEV[:-1])]
    print('thr  S  | ' + ' | '.join('%-13s' % g for g, _ in groups))
    passing = {g: [] for g, _ in groups}
    common = []
    for t in THRESHOLDS:
        cells, good = [], {}
        for g, names in groups:
            m = sum((res[n][t]['mute'] for n in names), [])
            o = sum((res[n][t]['open'] for n in names), [])
            if g != 'DYN':  # a class with fewer than 5 attacks in a file is not judged
                m, o = (m if len(m) >= 5 else []), (o if len(o) >= 5 else [])
            good[g] = ok(m, o)
            if good[g]:
                passing[g].append(11 - t)
            cells.append('%s /%s%s' % (med(m), med(o), '*' if good[g] else ' '))
        if good['DYN'] and good['dev DI pooled']:
            common.append(11 - t)
        print('%3d %3d | ' % (t, 11 - t) + ' | '.join(cells))
    for g, v in passing.items():
        print(f'  passing S, {g}: {sorted(v) if v else "none"}')
    print(f'  one S passing both dev DI pooled and dynamic.wav: {sorted(common) if common else "none"}')

if __name__ == '__main__':
    main(*sys.argv[1:5])
