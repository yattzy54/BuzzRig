#!/usr/bin/env python3
"""11-amp-double: Reverb tail before and after: RT60 by octave (T30 of the Schroeder curve), stability at Decay 100 %, Freeze hold.
usage: 11-amp-double-tail.py <base src/buzzrig/dsp> <candidate src/buzzrig/dsp> <work dir> (numpy, scipy; builds through 11-amp-double-noise.py)"""
import importlib.util, pathlib, subprocess, sys
import numpy as np
from scipy.signal import butter, sosfiltfilt
spec = importlib.util.spec_from_file_location('noise', pathlib.Path(__file__).with_name('11-amp-double-noise.py')); N = importlib.util.module_from_spec(spec); spec.loader.exec_module(N)
N.MAIN = '''
#include "ReverbEngine.h"
#include <cstdio>
#include <memory>
using namespace buzzrig; using M = FdnShimmerReverb::Mode;
// argv: rate, mode, decay, shimmer, freeze (0/1), seconds, file. 0.5 s of noise, then silence; Freeze is pressed at 0.5 s.
int main(int, char** v) { const double sr = atof(v[1]); const int B = 512, n = int(atof(v[6]) * sr); auto r = std::make_unique<FdnShimmerReverb>(); r->prepare(sr, B);
  FILE* f = fopen(v[7], "wb"); unsigned s = 1; for (int p = 0; p + B <= n; p += B) { juce::AudioBuffer<float> b(2, B); const bool on = p < sr / 2;
    for (int i = 0; i < B; ++i) for (int c = 0; c < 2; ++c) { s = s * 1664525u + 1013904223u; b.d[c][i] = on ? 0.2f * (float(s >> 8) / 8388608.0f - 1.0f) : 0.0f; }
    r->process(b, true, float(atof(v[3])), 1.0f, float(atof(v[4])), false, 20.0f, 10000.0f, M(atoi(v[2])), 0.0f, 2.0f, atoi(v[5]) && !on);
    fwrite(b.d[0].data(), 4, B, f); } fclose(f); }
'''
base, cand, work = map(pathlib.Path, sys.argv[1:4])
for n, s in (('base', base), ('cand', cand)): N.build(s, work / n, False)
def run(sr, mode, decay, shim, freeze, sec):
    fs = [work / f'{n}.f32' for n in ('base', 'cand')]
    ps = [subprocess.Popen([work / n / 'run', *map(str, (sr, mode, decay, shim, freeze, sec)), f]) for n, f in zip(('base', 'cand'), fs)]
    assert not any(p.wait() for p in ps); out = [np.fromfile(f, np.float32).astype(np.float64) for f in fs]
    for f in fs: f.unlink()
    assert all(np.isfinite(o).all() for o in out); return out
def t30(x, sr, fc):
    y = sosfiltfilt(butter(3, [fc / 2**.5, min(fc * 2**.5, sr * .45)], 'band', fs=sr, output='sos'), x[int(.6 * sr):])
    e = 10 * np.log10(np.cumsum(y[::-1] ** 2)[::-1] / np.sum(y ** 2) + 1e-30); a, b = np.argmax(e < -5), np.argmax(e < -35)
    return -60 / np.polyfit(np.arange(a, b, 32) / sr, e[a:b:32], 1)[0] if b > a else float('nan')
names = ('legacy', 'room', 'hall', 'plate', 'shimmer'); octs = (125, 250, 500, 1000, 2000, 4000, 8000)
for sr in (44100, 48000, 96000):
    worst = (0, ''); sd = -300
    for m, name in enumerate(names):
        for decay in (0.5, 1.0):
            for shim in ((0.0, 1.0) if m == 0 else (0.0,)):
                b, c = run(sr, m, decay, shim, 0, 24); t = [(t30(b, sr, f), t30(c, sr, f)) for f in octs]; assert np.isfinite(t).all()
                w = max((abs(y / x - 1) * 100, f'{name} decay {decay} shim {shim} {f} Hz: {x:.3f} -> {y:.3f} s') for (x, y), f in zip(t, octs)); worst = max(worst, w); sd = max(sd, N.db(c - b, b))
                if sr == 48000: print(f'  {name} decay {decay} shim {shim}: RT60 125..8k ' + ' '.join(f'{x:.2f}/{y:.2f}' for x, y in t))
    print(f'{sr} Hz: worst RT60 change {worst[0]:.4f} % ({worst[1]}); worst difference of the output {sd:.1f} dB', flush=True)
    lev = lambda x, t: 10 * np.log10(np.mean(x[int(t * sr):int((t + 2) * sr)] ** 2) + 1e-30)
    for what, m, shim, fr in (('freeze hold', 4, 0.0, 1), ('decay 1, legacy + shimmer', 0, 1.0, 0), ('decay 1, shimmer', 4, 0.0, 0)):
        o = run(sr, m, 1.0, shim, fr, 122); print(f'  {what}: ' + '; '.join(n + ' ' + ' '.join(f'{lev(x, t):.3f}' for t in (3, 30, 60, 119)) for n, x in zip(('base', 'cand'), o)) + ' dBFS at 3/30/60/119 s', flush=True)
