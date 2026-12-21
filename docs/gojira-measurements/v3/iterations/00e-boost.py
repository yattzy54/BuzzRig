#!/usr/bin/env python3
"""00e-boost · M2 Fortin Nameless Suite X, Grind (Boost) isolated capture.

Run from repository root with numpy; the output directory must not exist.
Reuses probe/metrics from 00e-vintage.py. Criteria are fixed in 00e-boost.md before the run.
"""
import csv
import importlib.util
from pathlib import Path
import subprocess
import sys
import time

import numpy as np

here = Path(__file__).parent
def load(name, file):
    s = importlib.util.spec_from_file_location(name, here/file)
    m = importlib.util.module_from_spec(s); s.loader.exec_module(m); return m
base = load('capture', '00e-rabea-capture.py')
vin = load('vintage', '00e-vintage.py')

AU = ('<AU "AU: Fortin Nameless Suite X (Neural DSP)" "Neural DSP: Fortin Nameless Suite X" "" '
      '1635085670 1179536728 1313100624')
# All neighbouring sections OFF, unity I/O, Transpose 0 st, Pre FX section ON, Grind OFF
BASE_OFF = {0: .5, 1: .5, 2: 0, 4: .5, 5: 0, 7: 1, 8: 0, 10: 0, 14: 0, 15: .5,
            16: 0, 26: 0, 47: 0, 59: 0}


def make_rpp(in_wav, out_wav, sr, dur, bypass, params):
    merged = {**BASE_OFF, **params}
    env = '\n'.join(f'      <PARMENV {k}:{k} 0 1 0.5\n        ACT 1 -1\n        PT 0 {v:.9g} 1\n      >'
                    for k, v in sorted(merged.items()))
    return f'''<REAPER_PROJECT 0.1 "7.86/macOS-arm64" 1797680000 0
  SAMPLERATE {sr} 1 0
  RENDER_FILE "{out_wav}"
  RENDER_PATTERN ""
  RENDER_FMT 0 2 {sr}
  RENDER_1X 2
  RENDER_RANGE 1 0 {dur:.3f} 18 0
  RENDER_RESAMPLE 3 0 1
  RENDER_ADDTOPROJ 0
  RENDER_STEMS 0
  RENDER_DITHER 0
  <RENDER_CFG
    ZXZhdyAAAQ==
  >
  MASTER_NCH 2 2
  MASTER_VOLUME 1 0 -1 -1 1
  <TRACK {{A1B2C3D4-0002-4000-8000-0000000000E1}}
    NAME "Fortin00e"
    VOLPAN 1 0 -1 -1 1
    NCHAN 2
    FX 1
    MAINSEND 1 0
    <FXCHAIN
      SHOW 0
      LASTSEL 0
      DOCKED 0
      BYPASS {1 if bypass else 0} 0 0
      {AU}
      >
      WAK 0 0
{env}
    >
    <ITEM
      POSITION 0
      LENGTH {dur:.3f}
      FADEIN 1 0 0 1 0 0 0
      FADEOUT 1 0 0 1 0 0 0
      VOLPAN 1 0 1 -1
      <SOURCE WAVE
        FILE "{in_wav}"
      >
    >
  >
>
'''


def main():
    work = Path(sys.argv[1]).resolve()
    work.mkdir(parents=True, exist_ok=False)
    linear = '--linear' in sys.argv[2:]
    rows, fail = [], False
    for sr in ((48000,) if linear else (48000, 44100, 96000)):
        source = work/f'probe_{sr}.wav'
        x, segments = vin.probe(sr, source, linear)
        print(f'INPUT {sr} SHA256={base.sha256_file(source)}', flush=True)
        dur = len(x)/sr
        cases = [('bypass', {}, True), ('off', {14: 0}, False), ('center', {14: 1}, False),
                 ('repeat', {14: 1}, False)]
        if sr == 48000 and not linear:
            cases += [('secoff_grindoff', {7: 0, 14: 0}, False), ('secoff_grindon', {7: 0, 14: 1}, False)]
            cases += [(f'boost{p}', {14: 1, 15: p/100}, False) for p in (0, 5, 10, 15, 25, 75, 100)]
            cases += [('zuul_on', {8: 1, 14: 0}, False), ('hex_on', {10: 1, 14: 0}, False)]
        if sr == 44100 and not linear:
            cases += [('repeat2', {14: 1}, False), ('repeat3', {14: 1}, False)]
        center = None
        for name, changes, byp in cases:
            path = work/f'{sr}_{name}.wav'
            rpp = path.with_suffix('.rpp')
            rpp.write_text(make_rpp(source, path, sr, dur, byp, changes))
            t0 = time.monotonic()
            for attempt in (1, 2):  # REAPER -newinst occasionally exits without a file; one retry, logged
                try:
                    run = subprocess.run([base.REAPER_BIN, '-newinst', '-nosplash', '-renderproject', str(rpp)],
                                         capture_output=True, timeout=90)
                except subprocess.TimeoutExpired:
                    run = None
                if path.exists():
                    break
                print(f'RETRY {name}: attempt {attempt} produced no file (rc={run.returncode if run else "timeout"})', flush=True)
            if not path.exists():
                raise RuntimeError(f'{name}: no render after retry')
            rate, y, right, fmt = base.read_wav(path)
            if rate != sr or len(y) != len(x) or not np.isfinite(y).all() or not np.isfinite(right).all():
                raise RuntimeError(f'Invalid render {name}: {fmt}, samples={len(y)} expected={len(x)}')
            result = [vin.metrics(x, y, sr, s) for s in segments]
            for r in result:
                rows.append(dict(sr=sr, case=name, **r))
            ctrl = next(r for r in result if r['segment'] == '1k_control')
            i = int(1.7*sr)
            lag = int(np.argmax(abs(y[i-200:i+200]))) - 200
            verdict = 'INFO'
            if name in ('bypass', 'off', 'secoff_grindoff'):
                x32 = x.astype(np.float32).astype(np.float64)  # the input as stored in the float32 WAV
                d = np.max(abs(y[int(1.5*sr):] - x32[int(1.5*sr):len(y)]))
                ok = (d == 0) if name == 'bypass' else (abs(lag) <= 1 and abs(ctrl['fund_gain_db']) <= .1)
                verdict = f'{"PASS" if ok else "FAIL"} lag={lag} maxDiffVsInput={d:.3g}'
                fail |= not ok
            elif name == 'center':
                center = y
                ok = ctrl['output_rms_db'] > -100
                verdict = 'PASS' if ok else 'FAIL'
                fail |= not ok
            elif name.startswith('repeat'):
                d = np.max(abs(y[int(1.5*sr):] - center[int(1.5*sr):]))
                ok = d <= 1e-5
                verdict = f'{"PASS" if ok else "FAIL"} maxDiff={d:.3g}'
                fail |= not ok
            print(f'{sr} {name} {verdict} gain1k={ctrl["fund_gain_db"]:+.3f} dB lag={lag} wall={time.monotonic()-t0:.2f}s', flush=True)
            fields = list(dict.fromkeys(k for r in rows for k in r))
            with (work/'metrics.csv').open('w', newline='') as f:
                w = csv.DictWriter(f, fieldnames=fields); w.writeheader(); w.writerows(rows)
    return int(fail)


if __name__ == '__main__':
    sys.exit(main())
