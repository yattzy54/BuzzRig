#!/usr/bin/env python3
"""01c diagnostic: onset (first 2 ms-smoothed envelope sample above 5 % of that render's own burst maximum)
of each OCT voice vs the dry channel, from the renders written by 01c.py. Usage: 01c-onset.py RUN_DIR [SR]"""
import sys, wave
from pathlib import Path
d = Path(sys.argv[1]); SR = int(sys.argv[2]) if len(sys.argv) > 2 else 48000
def read(p):
    w = wave.open(str(p)); n = w.getnframes(); b = w.readframes(n); ch = w.getnchannels(); sw = w.getsampwidth()
    return [int.from_bytes(b[i*ch*sw:i*ch*sw+sw], 'little', signed=True) / 2**(8*sw-1) for i in range(n)]
def onset(x, frac=0.05):
    k = int(0.002*SR); a = SR - int(0.02*SR); seg = [abs(v) for v in x[a:a+int(0.6*SR)]]
    env = []; acc = 0.0
    for i, v in enumerate(seg):
        acc += v
        if i >= k: acc -= seg[i-k]
        env.append(acc/k)
    m = max(env)
    return next(i for i, e in enumerate(env) if e > frac*m) + a - SR
print('config voice onset_dry onset_voice diff(samples)')
for tag in sorted({p.name.rsplit('-', 1)[0] for p in d.glob('*-dry.wav')}):
    pass
for p in sorted(d.glob('*-dry.wav')):
    tag = p.name[:-8]
    od = onset(read(p))
    for v in ('oct1', 'oct2'):
        ov = onset(read(d / f'{tag}-{v}.wav'))
        print(tag, v, od, ov, ov - od)
