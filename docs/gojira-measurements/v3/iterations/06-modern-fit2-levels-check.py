#!/usr/bin/env python3
"""06-modern-fit2 · level-transition check of the C++ core against 06-modern-fit2-levels.csv (8 frequencies x 12 levels, Rabea X Modern).
  uv run --offline --with numpy python3 docs/gojira-measurements/v3/iterations/06-modern-fit2-levels-check.py <fuzz_test binary> <work dir>
Only one scalar (corrT = 0.03) was chosen with this set; the shape of the transition itself is not fitted."""
import csv, importlib.util, subprocess, sys
from pathlib import Path
import numpy as np
HERE = Path(__file__).parent
def load(name, file):
    spec = importlib.util.spec_from_file_location(name, HERE/file); m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m); return m
fit2 = load('fit2ref', '06-modern-fit2-ref.py'); ref06 = fit2.ref06; base = ref06.base
BIN, W = sys.argv[1], Path(sys.argv[2]); W.mkdir(parents=True, exist_ok=True)
x, segs = fit2.levels_probe(); src = W/'levels.wav'; base.write_wav_f32(src, x, x, 48000)
R = {(r['case'], int(r['f']), int(r['level'])): float(r['gain_db']) for r in csv.DictReader(open(HERE/'06-modern-fit2-levels.csv'))}
KN = {'center': dict(fuzz=50, bass=0, treble=0), 'bass0': dict(fuzz=50, bass=-12, treble=0), 'bass100': dict(fuzz=50, bass=12, treble=0),
      'treble0': dict(fuzz=50, bass=0, treble=-12), 'treble100': dict(fuzz=50, bass=0, treble=12), 'fuzz75': dict(fuzz=75, bass=0, treble=0), 'fuzz100': dict(fuzz=100, bass=0, treble=0)}
print('case        rms|err| all levels   max|err| all   rms|err| transition (-60..-42)   max (-60..-42)')
for case, kn in KN.items():
    out = W/f'{case}.wav'; subprocess.run([BIN, '--render', str(src), str(out), 'mode=1'] + [f'{k}={v}' for k, v in kn.items()], check=True)
    y = base.read_wav(out)[1]; e_all = []; e_tr = []
    for (f, lv), s, n in [(m, s, n) for m, s, n in segs]:
        seg = y[s+round(.1*48000):s+round(.2*48000)]; dc, amps = ref06.fit(seg, f)
        e = ref06.db(amps[0])-lv-R[(case, f, lv)]; e_all.append(e)
        if -60 <= lv <= -42: e_tr.append(e)
    a, t = np.array(e_all), np.array(e_tr)
    print('%-10s  %5.2f  %5.2f   %5.2f  %5.2f' % (case, np.sqrt(np.mean(a**2)), abs(a).max(), np.sqrt(np.mean(t**2)), abs(t).max()))
