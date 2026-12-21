#!/usr/bin/env python3
"""08-zuul-ref · capture of Fortin Zuul (AU "Fortin Nameless Suite X", Pre FX section, Zuul only) in REAPER.

    uv run --with numpy python3 docs/gojira-measurements/v3/iterations/08-zuul-ref-capture.py WORKDIR [static|timing|freq|all]

Everything except Pre FX + Zuul is OFF (same BASE_OFF as 00e-boost). Zuul Threshold (AU param 9, 0..1 = 0..100 %) is
set by a constant parameter envelope. Probes are mono sines duplicated to L/R, float32, 48 kHz.
  static : 1 kHz level staircase up (-90..-10 dBFS peak, 2 dB, 0.5 s) then down; gain per level = hysteresis + range
  freq   : same staircase (up only, -80..-20, 0.3 s) at 55/120/400/1000/4000 Hz  -> detector HPF
  timing : low tone (closed) -> 100 ms loud burst -> low tone; the low tone keeps the signal alive so y/x gives the gain
           envelope during opening (attack) and closing (hold + release). Needs thresholds from static (low level
           per threshold = close threshold - 8 dB), passed through WORKDIR/low_levels.json written by the analysis.
"""
import importlib.util
import json
import subprocess
import sys
import time
from pathlib import Path

import numpy as np

here = Path(__file__).parent
spec = importlib.util.spec_from_file_location('capture', here / '00e-rabea-capture.py')
base = importlib.util.module_from_spec(spec); spec.loader.exec_module(base)

SR = 48000
AU = ('<AU "AU: Fortin Nameless Suite X (Neural DSP)" "Neural DSP: Fortin Nameless Suite X" "" '
      '1635085670 1179536728 1313100624')
BASE_OFF = {0: .5, 1: .5, 2: 0, 4: .5, 5: 0, 7: 1, 8: 1, 10: 0, 14: 0, 15: .5, 16: 0, 26: 0, 47: 0, 59: 0}
THRESHOLDS = (0, 10, 20, 35, 50, 65, 80, 100)


def amp(db_peak):
    return 10 ** (db_peak / 20)


def seg(f, db, dur, sr=SR):
    n = int(round(dur * sr))
    return (amp(db) * np.sin(2 * np.pi * f * np.arange(n) / sr)).astype(np.float32)


def silence(dur, sr=SR):
    return np.zeros(int(round(dur * sr)), np.float32)


def staircase(f, levels, dur):
    return np.concatenate([seg(f, l, dur) for l in levels])


def make_rpp(in_wav, out_wav, dur, params):
    merged = {**BASE_OFF, **params}
    env = '\n'.join(f'      <PARMENV {k}:{k} 0 1 0.5\n        ACT 1 -1\n        PT 0 {v:.9g} 1\n      >'
                    for k, v in sorted(merged.items()))
    return f'''<REAPER_PROJECT 0.1 "7.86/macOS-arm64" 1797680000 0
  SAMPLERATE {SR} 1 0
  RENDER_FILE "{out_wav}"
  RENDER_PATTERN ""
  RENDER_FMT 0 2 {SR}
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
  <TRACK {{A1B2C3D4-0002-4000-8000-0000000000E2}}
    NAME "Zuul"
    VOLPAN 1 0 -1 -1 1
    NCHAN 2
    FX 1
    MAINSEND 1 0
    <FXCHAIN
      SHOW 0
      LASTSEL 0
      DOCKED 0
      BYPASS 0 0 0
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


def render(work, name, x, params):
    inp = work / f'{name}_in.wav'
    out = work / f'{name}_out.wav'
    base.write_wav_f32(inp, x, x, SR)
    rpp = work / f'{name}.rpp'
    rpp.write_text(make_rpp(inp, out, len(x) / SR, params))
    for attempt in (1, 2, 3):
        if out.exists():
            out.unlink()
        try:
            subprocess.run([base.REAPER_BIN, '-newinst', '-nosplash', '-renderproject', str(rpp)], capture_output=True, timeout=180)
        except subprocess.TimeoutExpired:
            pass
        if out.exists():
            break
        print(f'RETRY {name} attempt {attempt}', flush=True)
    if not out.exists():
        raise RuntimeError(f'no render for {name}')
    rate, y, r, fmt = base.read_wav(out)
    assert rate == SR and len(y) == len(x), (rate, len(y), len(x))
    return y


def main():
    work = Path(sys.argv[1]).resolve(); work.mkdir(parents=True, exist_ok=True)
    what = sys.argv[2] if len(sys.argv) > 2 else 'all'
    meta = {}
    t0 = time.time()
    if what in ('static', 'all'):
        up = list(range(-90, -9, 2)); down = up[::-1]
        x = np.concatenate([silence(1.5), staircase(1000, up, 0.5), staircase(1000, down, 0.5)])
        np.save(work / 'static_x.npy', x)
        for p in THRESHOLDS:
            y = render(work, f'static_t{p}', x, {9: p / 100})
            np.save(work / f'static_t{p}_y.npy', y.astype(np.float32))
            print('static', p, f'{time.time() - t0:.0f}s', flush=True)
    if what in ('freq', 'all'):
        lv = list(range(-80, -19, 2))
        for f in (55, 120, 400, 1000, 4000):
            x = np.concatenate([silence(1.0), staircase(f, lv, 0.3)])
            np.save(work / f'freq_{f}_x.npy', x)
            for p in (35, 65):
                y = render(work, f'freq_{f}_t{p}', x, {9: p / 100})
                np.save(work / f'freq_{f}_t{p}_y.npy', y.astype(np.float32))
            print('freq', f, f'{time.time() - t0:.0f}s', flush=True)
    if what in ('timing', 'all'):
        low = json.loads((work / 'low_levels.json').read_text())   # {"35": -60.0, ...} dBFS peak, 1 kHz
        for p, lo in low.items():
            parts = [seg(1000, lo, 1.5)]
            for blen in (5, 20, 100):
                parts += [seg(1000, -20, blen / 1000), seg(1000, lo, 1.2)]
            x = np.concatenate(parts)
            np.save(work / f'timing_t{p}_x.npy', x)
            y = render(work, f'timing_t{p}', x, {9: int(p) / 100})
            np.save(work / f'timing_t{p}_y.npy', y.astype(np.float32))
            print('timing', p, f'{time.time() - t0:.0f}s', flush=True)
    (work / 'meta.json').write_text(json.dumps({'au': AU, 'base_off': BASE_OFF, 'sr': SR, 'thresholds': THRESHOLDS}))


if __name__ == '__main__':
    main()
