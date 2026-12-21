#!/usr/bin/env python3
"""06-vintage · reference sweep of Rabea X Colossus Fuzz Vintage: frequency response at three levels per knob setting.

Run from the repository root:  uv run --offline --with numpy python3 -u docs/gojira-measurements/v3/iterations/06-vintage-ref.py <new dir>
Add --modern for Modern mode (06-modern-ref*.csv). Add --heldout for the 12.5/37.5/62.5/87.5 % validation set (06-vintage-ref-heldout.csv). Writes <dir>/probe.wav, renders, and 06-vintage-ref.csv (columns: case,f,level,gain_db,h2..h5,rms_db,peak_db,dc).
Settings: Vintage, other sections OFF, Unity I/O (00e template). Tone windows are least-squares sine fits at the known frequency.
"""
import csv, importlib.util, subprocess, sys
from pathlib import Path
import numpy as np

spec = importlib.util.spec_from_file_location('capture', Path(__file__).with_name('00e-rabea-capture.py'))
base = importlib.util.module_from_spec(spec); spec.loader.exec_module(base)
SR = 48000
FREQS = [40,50,63,80,100,125,160,200,250,320,400,500,630,800,1000,1250,1600,2000,2500,3150,4000,5000,6300,8000,10000,12500]
LEVELS = [-84,-36,-12]
TONE = 0.25
LONG_F, LONG_DB, LONG_T = 200, -18, 1.5


def build():
    parts = [np.zeros(2*SR)]
    segs = []
    pos = 2*SR
    def add(x, meta):
        nonlocal pos
        segs.append((meta, pos, len(x))); parts.append(x); pos += len(x)
    for level in LEVELS:
        for f in FREQS:
            n = round(TONE*SR); t = np.arange(n)/SR
            x = np.sin(2*np.pi*f*t)*10**(level/20)
            k = round(.005*SR); x[:k] *= np.linspace(0,1,k); x[-k:] *= np.linspace(1,0,k)
            add(x, (f, level))
    n = round(LONG_T*SR); t = np.arange(n)/SR
    x = np.sin(2*np.pi*LONG_F*t)*10**(LONG_DB/20)
    k = round(.005*SR); x[:k] *= np.linspace(0,1,k); x[-k:] *= np.linspace(1,0,k)
    add(x, ('long', LONG_DB))
    parts.append(np.zeros(SR//2))
    return np.concatenate(parts), segs


def fit(y, f, n_harm=5):
    """Least-squares amplitude of harmonics 1..n and DC over y (known f)."""
    t = np.arange(len(y))/SR
    cols = [np.ones_like(t)]
    ks = [k for k in range(1, n_harm+1) if k*f < SR/2*0.95]
    for k in ks:
        cols += [np.sin(2*np.pi*k*f*t), np.cos(2*np.pi*k*f*t)]
    a = np.linalg.lstsq(np.stack(cols, 1), y, rcond=None)[0]
    amps = [float(np.hypot(a[1+2*i], a[2+2*i])) for i in range(len(ks))]
    return float(a[0]), amps


def db(x): return 20*np.log10(max(x, 1e-12))


def main():
    work = Path(sys.argv[1]).resolve(); work.mkdir(parents=True, exist_ok=False)
    x, segs = build()
    src = work/'probe.wav'; base.write_wav_f32(src, x, x, SR)
    base.SR, base.DUR_SEC = SR, len(x)/SR
    print('probe SHA256', base.sha256_file(src), flush=True)
    held = '--heldout' in sys.argv
    modern = '--modern' in sys.argv   # Colossus Fuzz Mode = Modern (AU param 70 = 1); writes 06-modern-ref*.csv
    cases = {f'{k}{p}': {pid: p/100} for p in (12.5, 37.5, 62.5, 87.5) for k, pid in (('fuzz', 68), ('bass', 71), ('treble', 72))} if held else {'center': {}, 'fuzz0': {68: 0}, 'fuzz25': {68: .25}, 'fuzz75': {68: .75}, 'fuzz100': {68: 1},
             'bass0': {71: 0}, 'bass100': {71: 1}, 'treble0': {72: 0}, 'treble25': {72: .25}, 'treble75': {72: .75}, 'treble100': {72: 1}}
    rows = []
    for name, ch in cases.items():
        out = work/f'{name}.wav'; rpp = work/f'{name}.rpp'
        rpp.write_text(base.make_rpp(src, out, False, {55: 1, 70: 1 if modern else 0, 73: 1, **ch}))
        for attempt in range(3):   # REAPER occasionally exits non-zero on start-up while another instance is closing
            r = subprocess.run([base.REAPER_BIN, '-newinst', '-nosplash', '-renderproject', str(rpp)], capture_output=True, timeout=120)
            if not r.returncode and out.exists(): break
        else:
            raise RuntimeError(f'{name}: {r.stderr!r}')
        sr, y, _, _ = base.read_wav(out)
        assert sr == SR and len(y) == len(x) and np.isfinite(y).all()
        for (meta, s, n) in segs:
            if meta[0] == 'long':
                for w in range(14):   # 100 ms windows after 100 ms
                    seg = y[s+round((.1+w*.1)*SR): s+round((.2+w*.1)*SR)]
                    dc, amps = fit(seg, LONG_F)
                    rows.append(dict(case=name, f=f'long{w}', level=LONG_DB, gain_db=db(amps[0])-LONG_DB, dc=dc,
                                     rms_db=db(np.sqrt(np.mean(seg**2))), peak_db=db(np.max(abs(seg-dc))),
                                     **{f'h{k+1}_dbc': db(a/amps[0]) for k, a in enumerate(amps) if k}))
                continue
            f, level = meta
            seg = y[s+round(.1*SR): s+round(.2*SR)]
            dc, amps = fit(seg, f)
            rows.append(dict(case=name, f=f, level=level, gain_db=db(amps[0])-level, dc=dc,
                             rms_db=db(np.sqrt(np.mean((seg-dc)**2))), peak_db=db(np.max(abs(seg-dc))),
                             **{f'h{k+1}_dbc': db(a/amps[0]) for k, a in enumerate(amps) if k}))
        print(name, 'done', flush=True)
    fields = list(dict.fromkeys(k for r in rows for k in r))
    with open(Path(__file__).with_name(('06-modern' if modern else '06-vintage')+('-ref-heldout.csv' if held else '-ref.csv')), 'w', newline='') as fh:
        w = csv.DictWriter(fh, fieldnames=fields); w.writeheader(); w.writerows(rows)
    return 0

if __name__ == '__main__':
    sys.exit(main())
