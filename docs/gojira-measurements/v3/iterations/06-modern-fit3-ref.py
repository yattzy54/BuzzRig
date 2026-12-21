#!/usr/bin/env python3
"""06-modern-fit3 · independent level-transition reference (Rabea X Colossus Fuzz Modern, REAPER CLI -newinst, same rig as 06-modern-fit2-ref.py).
  uv run --offline --with numpy python3 -u docs/gojira-measurements/v3/iterations/06-modern-fit3-ref.py <new dir>   -> 06-modern-fit3-levels-val.csv
Validation only: 8 frequencies that 06-modern-fit2-levels.csv does not contain, 12 levels -84...-6 dBFS, cases the fit never saw
(centre, bass0, treble0, treble100, fuzz75 and the unseen knob positions bass62.5, treble37.5, fuzz37.5).
Captured BEFORE any 06-modern-fit3 code change is judged against it."""
import csv, importlib.util, sys
from pathlib import Path
import numpy as np
HERE = Path(__file__).parent
def load(name, file):
    spec = importlib.util.spec_from_file_location(name, HERE/file); m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m); return m
fit2 = load('fit2ref', '06-modern-fit2-ref.py'); ref06 = fit2.ref06; base = ref06.base; SR = ref06.SR
FREQS = [70, 150, 300, 800, 2000, 5000, 8000, 12000]
CASES = {'center': {}, 'bass0': {71: 0}, 'treble0': {72: 0}, 'treble100': {72: 1}, 'fuzz75': {68: .75}, 'bass62.5': {71: .625}, 'treble37.5': {72: .375}, 'fuzz37.5': {68: .375}}
def probe():
    parts = [np.zeros(2*SR)]; segs = []; pos = 2*SR
    for level in fit2.LV_LEVELS:
        for f in FREQS:
            n = round(0.25*SR); t = np.arange(n)/SR
            x = np.sin(2*np.pi*f*t)*10**(level/20); k = round(.005*SR); x[:k] *= np.linspace(0, 1, k); x[-k:] *= np.linspace(1, 0, k)
            segs.append(((f, level), pos, n)); parts.append(x); pos += n
    parts.append(np.zeros(SR//2)); return np.concatenate(parts), segs
def main():
    work = Path(sys.argv[1]).resolve(); work.mkdir(parents=True, exist_ok=False)
    x, segs = probe(); src = work/'probe.wav'; base.write_wav_f32(src, x, x, SR); base.SR, base.DUR_SEC = SR, len(x)/SR
    print('probe SHA256', base.sha256_file(src), flush=True)
    rows = []
    for name, ch in CASES.items():
        y = fit2.render(work, name, src, ch)
        for (f, level), s, n in segs:
            seg = y[s+round(.1*SR): s+round(.2*SR)]; dc, amps = ref06.fit(seg, f)
            rows.append(dict(case=name, f=f, level=level, gain_db=ref06.db(amps[0])-level, dc=dc, **{f'h{k+1}_dbc': ref06.db(a/amps[0]) for k, a in enumerate(amps) if k}))
        print(name, 'done', flush=True)
    with open(HERE/'06-modern-fit3-levels-val.csv', 'w', newline='') as fh:
        w = csv.DictWriter(fh, fieldnames=list(rows[0])); w.writeheader(); w.writerows(rows)
if __name__ == '__main__': main()
