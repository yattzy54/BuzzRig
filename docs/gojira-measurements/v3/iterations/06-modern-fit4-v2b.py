#!/usr/bin/env python3
"""06-modern-fit4 · V2.b: what the reference output at Fuzz 0 consists of (DC vs signal), and the silence fade of the reference.
  <venv>/bin/python 06-modern-fit4-v2b.py [fuzz_test]   (needs pedalboard and the installed AU)"""
import importlib.util, subprocess, sys, tempfile
from pathlib import Path
import numpy as np
HERE = Path(__file__).resolve().parent; SR = 48000
sp = importlib.util.spec_from_file_location('host', HERE/'06-modern-fit4-host.py'); host = importlib.util.module_from_spec(sp); sp.loader.exec_module(host)
R = host.Rabea(); db = lambda v: 20*np.log10(max(float(np.sqrt(np.mean(np.square(v)))), 1e-12)); t = np.arange(SR)/SR
def cand(x, fz):
    d = Path(tempfile.mkdtemp()); host.base.write_wav_f32(d/'i.wav', x, x, SR)
    subprocess.run([sys.argv[1], '--render', d/'i.wav', d/'o.wav', 'mode=1', f'fuzz={fz}'], check=True); return host.base.read_wav(d/'o.wav')[1]
print('200 Hz sine; output with DC / DC alone / signal without DC, dBFS; core without DC')
for fz in (0, 25, 75, 100):
    for lv in (-90, -60, -48, -18):
        for sign in ((1, -1) if fz == 0 else (1,)):
            x = sign*np.sin(2*np.pi*200*t)*10**(lv/20); y = R.render(x, p68=fz/100)[SR//2:]
            c = db((lambda v: v-v.mean())(cand(x, fz)[SR//2:])) if len(sys.argv) > 1 else float('nan')
            print(f'fuzz {fz:3d} level {lv:4d} polarity {sign:+d}: total {db(y):7.2f}  DC {y.mean():+.2e} ({db(y.mean()):6.1f})  AC {db(y-y.mean()):7.2f}  core AC {c:7.2f}')
for name, x in (('digital silence', 0*t), ('noise -100 dBFS', 1e-5*np.random.default_rng(1).standard_normal(SR))):
    for lab, kw in (('fuzz on', dict(p68=0)), ('fuzz off', dict(p73=0))):
        y = R.render(x, **kw)[SR//2:]; print(f'{name:16s} {lab}: DC {y.mean():+.2e}  AC {db(y-y.mean()):.1f} dBFS')
print('1 kHz -12 dBFS onset after a background, level of 5 ms windows relative to steady, dB')
for lab, bg in (('digital silence', 0), ('-100 dBFS', 1e-5), ('-80 dBFS', 1e-4)):
    n = SR; tt = np.arange(n+15000)/SR; x = np.sin(2*np.pi*1000*tt)*np.where(np.arange(n+15000) < n, bg, .25); y = R.render(x)
    print(f'{lab:16s}', ' '.join('%5.1f' % (db(y[n+240*k:n+240*k+240])-db(y[n+12000:n+14400])) for k in range(8)))
