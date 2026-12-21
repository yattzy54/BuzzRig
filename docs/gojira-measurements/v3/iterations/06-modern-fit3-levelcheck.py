#!/usr/bin/env python3
"""06-modern-fit3 · level-transition check on the INDEPENDENT set 06-modern-fit3-levels-val.csv (8 new frequencies x 8 cases incl. unseen knob positions)
and on the fit2 set 06-modern-fit2-levels.csv (7 cases x 8 frequencies). Gain error = candidate - reference (dB) of the fundamental, per level.
  uv run --offline --with numpy python3 <this> <fuzz_test binary> <work dir> [--worst]
Prints rms/max error over -72...-30 dBFS ('transition') and over all levels per case; env vars of the binary pass through."""
import csv, importlib.util, subprocess, sys
from pathlib import Path
import numpy as np
HERE = Path(__file__).parent
def load(name, file):
    spec = importlib.util.spec_from_file_location(name, HERE/file); m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m); return m
fit2 = load('fit2ref', '06-modern-fit2-ref.py'); fit3 = load('fit3ref', '06-modern-fit3-ref.py'); ref06 = fit2.ref06; base = ref06.base
BIN, W = sys.argv[1], Path(sys.argv[2]); W.mkdir(parents=True, exist_ok=True)
KN = {'center': dict(fuzz=50, bass=0, treble=0), 'bass0': dict(fuzz=50, bass=-12, treble=0), 'bass100': dict(fuzz=50, bass=12, treble=0),
      'treble0': dict(fuzz=50, bass=0, treble=-12), 'treble100': dict(fuzz=50, bass=0, treble=12), 'fuzz75': dict(fuzz=75, bass=0, treble=0), 'fuzz100': dict(fuzz=100, bass=0, treble=0),
      'bass62.5': dict(fuzz=50, bass=3, treble=0), 'treble37.5': dict(fuzz=50, bass=0, treble=-3), 'fuzz37.5': dict(fuzz=37.5, bass=0, treble=0)}
def check(name, probe, csvname):
    x, segs = probe(); src = W/f'{name}.wav'; base.write_wav_f32(src, x, x, 48000)
    R = {(r['case'], int(r['f']), int(r['level'])): float(r['gain_db']) for r in csv.DictReader(open(HERE/csvname))}
    print(f'--- {name}\ncase           rms all  max all   rms -72..-30  max -72..-30  worst (f,level,err)')
    allr = []; tr_all = []
    for case in sorted({k[0] for k in R}):
        out = W/f'{name}_{case}.wav'; subprocess.run([BIN, '--render', str(src), str(out), 'mode=1'] + [f'{k}={v}' for k, v in KN[case].items()], check=True)
        y = base.read_wav(out)[1]; rows = []
        for (f, lv), s, n in segs:
            seg = y[s+round(.1*48000):s+round(.2*48000)]; dc, amps = ref06.fit(seg, f)
            rows.append((f, lv, ref06.db(amps[0])-lv-R[(case, f, lv)]))
        a = np.array([r[2] for r in rows]); t = np.array([r[2] for r in rows if -72 <= r[1] <= -30]); w = max(rows, key=lambda r: abs(r[2]))
        tr_all += list(t); allr += list(a)
        print('%-12s  %6.2f  %6.2f   %6.2f  %6.2f     %s' % (case, np.sqrt(np.mean(a**2)), abs(a).max(), np.sqrt(np.mean(t**2)), abs(t).max(), (w[0], w[1], round(w[2], 1))))
    print('ALL            %6.2f  %6.2f   %6.2f  %6.2f' % (np.sqrt(np.mean(np.square(allr))), np.abs(allr).max(), np.sqrt(np.mean(np.square(tr_all))), np.abs(tr_all).max()))
check('val', fit3.probe, '06-modern-fit3-levels-val.csv')
check('fit2set', fit2.levels_probe, '06-modern-fit2-levels.csv')
