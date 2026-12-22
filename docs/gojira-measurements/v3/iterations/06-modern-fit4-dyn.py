#!/usr/bin/env python3
"""06-modern-fit4 · dynamics probes: steady / decaying / stepped multi-harmonic tones and plucks, reference vs core.
  python 06-modern-fit4-dyn.py capture <work>            render the reference (fit set + held-out set) -> <work>/dyn_*.npy (local, not in Git)
  python 06-modern-fit4-dyn.py check <fuzz_test> <work>  RMS error of the core per window (core - reference, dB), fit set and held-out set
The held-out set (other notes, levels, spectra and knob positions) was captured before any candidate was chosen. capture needs pedalboard."""
import os, subprocess, sys, importlib.util
from pathlib import Path
import numpy as np
HERE = Path(__file__).resolve().parent; SR = 48000
def load(name, file):
    spec = importlib.util.spec_from_file_location(name, HERE/file); m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m); return m
base = load('cap', '00e-rabea-capture.py')
def db(v): return 20*np.log10(np.sqrt(np.mean(np.square(v)))+1e-9)
def tone(f, T, spec):
    t = np.arange(round(T*SR))/SR
    x = {'saw': lambda: sum(np.sin(2*np.pi*k*f*t)/k for k in range(1, 9)), 'sin': lambda: np.sin(2*np.pi*f*t),
         'str': lambda: sum(np.sin(2*np.pi*k*f*t*(1+2e-4*k*k)+k*k)*np.exp(-t*k*.6)*abs(np.sin(np.pi*k*.13))/k for k in range(1, 25))}[spec]()   # 'str': stiff string, picked at 13 %
    return t, x/np.max(abs(x))
def build(sets):
    parts = [np.zeros(SR)]; segs = []
    def add(n, x): segs.append((n, sum(map(len, parts)), len(x))); parts.extend([x, np.zeros(SR//4)])
    for spec, f, stat, dec in sets:
        for lv in stat: t, x = tone(f, .5, spec); add(f'stat {spec}{f} {lv}', x*10**(lv/20)*np.minimum(t/.002, 1))
        for lv in dec: t, x = tone(f, .8, spec); add(f'decay {spec}{f} {lv}', x*10**(lv/20)*np.minimum(t/.002, 1)*np.exp(-t/.12))
    x = np.concatenate(parts); return x+1e-5*np.random.default_rng(4).standard_normal(len(x)), segs   # -100 dBFS noise: keeps the silence fade of the reference out
FIT = [('saw', 55, range(-60, -5, 6), (-30, -18, -6)), ('sin', 55, range(-60, -5, 6), (-18,)), ('sin', 200, range(-60, -5, 6), (-18,))]
HELD = [('saw', 73.4, range(-57, -8, 8), (-27, -15)), ('str', 46.2, range(-57, -8, 8), (-27, -15)), ('str', 98, range(-57, -8, 8), (-27, -15)), ('str', 220, range(-57, -8, 8), (-27, -15))]
CASES = {'fit_center': (FIT, {}), 'fit_fuzz25': (FIT, {'fuzz': 25}), 'fit_fuzz100': (FIT, {'fuzz': 100}),
         'held_center': (HELD, {}), 'held_fuzz12.5': (HELD, {'fuzz': 12.5}), 'held_fuzz37.5': (HELD, {'fuzz': 37.5}), 'held_fuzz75': (HELD, {'fuzz': 75}), 'held_bass75': (HELD, {'bass': 75}), 'held_treble25': (HELD, {'treble': 25})}
PID = {'fuzz': 'p68', 'bass': 'p71', 'treble': 'p72'}
def capture(work):
    host = load('host', '06-modern-fit4-host.py'); R = host.Rabea()
    for name, (sets, kn) in CASES.items():
        x, _ = build(sets); np.save(work/f'dyn_{name}.npy', R.render(x, **{PID[k]: v/100 for k, v in kn.items()}).astype(np.float32)); print(name, flush=True)
def errors(binary, work, name, tag='c'):
    sets, kn = CASES[name]; x, segs = build(sets); src = work/f'dyn_{name.split("_")[0]}.wav'
    if not src.exists(): base.write_wav_f32(src, x, x, SR)
    args = [f'{k}={v if k == "fuzz" else (v/100-.5)*24}' for k, v in ({'fuzz': 50} | kn).items()]; out = work/f'{tag}{os.getpid()}_{name}.wav'
    subprocess.run([binary, '--render', src, out, 'mode=1']+args, check=True); y = base.read_wav(out)[1]; out.unlink(); r = np.load(work/f'dyn_{name}.npy')
    res = {}
    for n, s, l in segs:
        win = [(.2, .4)] if n.startswith('stat') else [(0, .02), (.02, .1), (.1, .3), (.3, .6)]
        res[n] = [db(y[s+round(a*SR):s+round(b*SR)])-db(r[s+round(a*SR):s+round(b*SR)]) for a, b in win]
    return res
def main():
    if sys.argv[1] == 'capture': work = Path(sys.argv[2]); work.mkdir(parents=True, exist_ok=True); return capture(work)
    work = Path(sys.argv[3])
    print('case             rms steady  max    rms attack 0-20ms  max    rms decay  max   worst')
    for name in CASES:
        e = errors(sys.argv[2], work, name); st = np.array([v for n, q in e.items() if n[0] == 's' for v in q]); at = np.array([q[0] for n, q in e.items() if n[0] == 'd']); de = np.array([v for n, q in e.items() if n[0] == 'd' for v in q[1:]])
        w = max(e, key=lambda n: max(map(abs, e[n]))); f = lambda a: '%6.2f %6.2f' % (np.sqrt(np.mean(a**2)), abs(a).max())
        print(f'{name:15s}', f(st), '   ', f(at), '      ', f(de), '  ', w, np.round(e[w], 1))
if __name__ == '__main__': main()
