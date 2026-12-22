#!/usr/bin/env python3
"""06-modern-fit4 · low-frequency phase lead of the output fundamental against the input level, reference vs core.
  <venv>/bin/python 06-modern-fit4-phase.py <old fuzz_test> <new fuzz_test> <work dir>   (needs pedalboard and the AU)"""
import importlib.util, subprocess, sys
from pathlib import Path
import numpy as np
HERE = Path(__file__).resolve().parent; SR = 48000
sp = importlib.util.spec_from_file_location('host', HERE/'06-modern-fit4-host.py'); host = importlib.util.module_from_spec(sp); sp.loader.exec_module(host)
W = Path(sys.argv[3]); W.mkdir(parents=True, exist_ok=True); LV = (-66, -42, -36, -30, -24, -18, -12, -6); n = SR//2; t = np.arange(n)/SR; R = host.Rabea()
def lead(y, f, k): seg = y[k*n+n//2:(k+1)*n]; tt = t[n//2:]; return np.degrees(np.angle(np.sum(seg*np.exp(-2j*np.pi*f*tt))*1j))
print('lead of the fundamental, deg: reference (its output is inverted) / old core / new core; input dBFS', *LV)
for f in (55, 110):
    x = np.concatenate([np.sin(2*np.pi*f*t)*10**(l/20) for l in LV]+[np.zeros(100)]); host.base.write_wav_f32(W/'p.wav', x, x, SR)
    for fz in (0, 12.5, 25, 50, 100):
        ys = [-R.render(x, p68=fz/100)]
        for b in sys.argv[1:3]: subprocess.run([b, '--render', W/'p.wav', W/'q.wav', 'mode=1', f'fuzz={fz}'], check=True); ys.append(np.concatenate([host.base.read_wav(W/'q.wav')[1][4:], np.zeros(4)]))
        print(f'{f:4d} Hz fuzz {fz:5} ', '  '.join('%4.0f/%4.0f/%4.0f' % tuple(lead(y, f, k) for y in ys) for k in range(len(LV))), flush=True)
