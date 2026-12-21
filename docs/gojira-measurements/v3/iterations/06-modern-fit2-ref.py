#!/usr/bin/env python3
"""06-modern-fit2 · additional Rabea X Colossus Fuzz Modern references (REAPER CLI, -newinst, same probe code as 06-vintage-ref.py).

  uv run --offline --with numpy python3 -u docs/gojira-measurements/v3/iterations/06-modern-fit2-ref.py anchors <new dir>
  uv run --offline --with numpy python3 -u docs/gojira-measurements/v3/iterations/06-modern-fit2-ref.py levels  <new dir>
  uv run --offline --with numpy python3 -u docs/gojira-measurements/v3/iterations/06-modern-fit2-ref.py validate <new dir>   (10/30/45/70/90 % of Fuzz, Bass, Treble -> 06-modern-fit2-validate.csv; validation only)
  uv run --offline --with numpy python3 -u docs/gojira-measurements/v3/iterations/06-modern-fit2-ref.py fuzzlo  <new dir>   (Fuzz 6.25 / 18.75 % -> 06-modern-fit2-fuzzlo.csv)

anchors: bass25/bass75 and fuzz hi-level knobs, same 26-frequency x (-84,-36,-12) probe as 06-modern-ref.csv  -> 06-modern-fit2-anchors.csv
         (the 12.5/37.5/62.5/87.5 held-out set is NOT used by the fit; these anchors are the missing 25/75 points of the Bass knob)
levels:  level transition, cases center/bass0/bass100/treble0/treble100/fuzz100, 8 frequencies x 11 levels (-84...-6) -> 06-modern-fit2-levels.csv
"""
import csv, importlib.util, subprocess, sys
from pathlib import Path
import numpy as np

HERE = Path(__file__).parent
def load(name, file):
    spec = importlib.util.spec_from_file_location(name, HERE/file); m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m); return m
ref06 = load('ref06', '06-vintage-ref.py'); base = ref06.base
SR = ref06.SR
LV_FREQS = [40, 100, 200, 500, 1000, 3150, 6300, 10000]
LV_LEVELS = [-84, -72, -60, -54, -48, -42, -36, -30, -24, -18, -12, -6]

def levels_probe():
    parts = [np.zeros(2*SR)]; segs = []; pos = 2*SR
    for level in LV_LEVELS:
        for f in LV_FREQS:
            n = round(0.25*SR); t = np.arange(n)/SR
            x = np.sin(2*np.pi*f*t)*10**(level/20); k = round(.005*SR); x[:k] *= np.linspace(0, 1, k); x[-k:] *= np.linspace(1, 0, k)
            segs.append(((f, level), pos, n)); parts.append(x); pos += n
    parts.append(np.zeros(SR//2)); return np.concatenate(parts), segs

def render(work, name, src, ch):
    out = work/f'{name}.wav'; rpp = work/f'{name}.rpp'
    rpp.write_text(base.make_rpp(src, out, False, {55: 1, 70: 1, 73: 1, **ch}))   # Modern, Fuzz active, other sections off
    for attempt in range(3):
        r = subprocess.run([base.REAPER_BIN, '-newinst', '-nosplash', '-renderproject', str(rpp)], capture_output=True, timeout=180)
        if not r.returncode and out.exists(): break
    else: raise RuntimeError(f'{name}: {r.stderr!r}')
    sr, y, _, _ = base.read_wav(out); assert sr == SR and np.isfinite(y).all(); return y

def main():
    mode, work = sys.argv[1], Path(sys.argv[2]).resolve(); work.mkdir(parents=True, exist_ok=False)
    if mode == 'anchors':
        x, segs = ref06.build(); cases = {'bass25': {71: .25}, 'bass75': {71: .75}}
    elif mode == 'validate':   # new knob positions (never seen by any fit or by the held-out inspection): 10/30/45/70/90 %
        x, segs = ref06.build(); cases = {f'{k}{p}': {pid: p/100} for p in (10, 30, 45, 70, 90) for k, pid in (('fuzz', 68), ('bass', 71), ('treble', 72))}
    elif mode == 'fuzzlo':   # extra Fuzz anchors between 0 and 25 % (the Fuzz 12.5 % held-out point lies between them)
        x, segs = ref06.build(); cases = {'fuzz6.25': {68: .0625}, 'fuzz18.75': {68: .1875}}
    else:
        x, segs = levels_probe(); cases = {'center': {}, 'bass0': {71: 0}, 'bass100': {71: 1}, 'treble0': {72: 0}, 'treble100': {72: 1}, 'fuzz100': {68: 1}, 'fuzz75': {68: .75}}
    src = work/'probe.wav'; base.write_wav_f32(src, x, x, SR); base.SR, base.DUR_SEC = SR, len(x)/SR
    print('probe SHA256', base.sha256_file(src), flush=True)
    rows = []
    for name, ch in cases.items():
        y = render(work, name, src, ch)
        for meta, s, n in segs:
            if meta[0] == 'long': continue
            f, level = meta
            seg = y[s+round(.1*SR): s+round(.2*SR)]; dc, amps = ref06.fit(seg, f)
            rows.append(dict(case=name, f=f, level=level, gain_db=ref06.db(amps[0])-level, dc=dc, rms_db=ref06.db(np.sqrt(np.mean((seg-dc)**2))),
                             peak_db=ref06.db(np.max(abs(seg-dc))), **{f'h{k+1}_dbc': ref06.db(a/amps[0]) for k, a in enumerate(amps) if k}))
        print(name, 'done', flush=True)
    fields = list(dict.fromkeys(k for r in rows for k in r))
    with open(HERE/{'anchors': '06-modern-fit2-anchors.csv', 'fuzzlo': '06-modern-fit2-fuzzlo.csv', 'validate': '06-modern-fit2-validate.csv'}.get(mode, '06-modern-fit2-levels.csv'), 'w', newline='') as fh:
        w = csv.DictWriter(fh, fieldnames=fields); w.writeheader(); w.writerows(rows)

if __name__ == '__main__': main()
