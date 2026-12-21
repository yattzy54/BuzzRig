#!/usr/bin/env python3
"""06-modern-fit3 · level transition of Rabea X Modern at low Fuzz (0, 6.25, 12.5, 18.75, 25 %) with the 06-modern-fit2 levels probe
(8 frequencies x 12 levels) -> 06-modern-fit3-levels-lowfuzz.csv. Needed because the mid-level gain expansion is absent at Fuzz 0 (linear) and present at 37.5-100 %."""
import csv, importlib.util, sys
from pathlib import Path
HERE = Path(__file__).parent
def load(name, file):
    spec = importlib.util.spec_from_file_location(name, HERE/file); m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m); return m
fit2 = load('fit2ref', '06-modern-fit2-ref.py'); ref06 = fit2.ref06; base = ref06.base; SR = ref06.SR
CASES = {'fuzz0': {68: 0.0}, 'fuzz6.25': {68: .0625}, 'fuzz12.5': {68: .125}, 'fuzz18.75': {68: .1875}, 'fuzz25': {68: .25}}
def main():
    work = Path(sys.argv[1]).resolve(); work.mkdir(parents=True, exist_ok=False)
    x, segs = fit2.levels_probe(); src = work/'probe.wav'; base.write_wav_f32(src, x, x, SR); base.SR, base.DUR_SEC = SR, len(x)/SR
    rows = []
    for name, ch in CASES.items():
        y = fit2.render(work, name, src, ch)
        for (f, level), s, n in segs:
            seg = y[s+round(.1*SR): s+round(.2*SR)]; dc, amps = ref06.fit(seg, f)
            rows.append(dict(case=name, f=f, level=level, gain_db=ref06.db(amps[0])-level, dc=dc, **{f'h{k+1}_dbc': ref06.db(a/amps[0]) for k, a in enumerate(amps) if k}))
        print(name, 'done', flush=True)
    with open(HERE/'06-modern-fit3-levels-lowfuzz.csv', 'w', newline='') as fh:
        w = csv.DictWriter(fh, fieldnames=list(rows[0])); w.writeheader(); w.writerows(rows)
if __name__ == '__main__': main()
