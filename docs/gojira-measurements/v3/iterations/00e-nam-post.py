#!/usr/bin/env python3
"""00e-nam-post · POST-HOC diagnosis of the B1/D1/D3/F1 FAILs of 00e-nam (criteria in 00e-nam.py are NOT changed).
Run:  uv run --with numpy --with scipy python3 -I docs/gojira-measurements/v3/iterations/00e-nam-post.py RUNDIR
Hypothesis (formed after seeing the run): at neutral controls the NAM wrapper is NAM Core followed by three biquads
(14 Hz HPF, 18 Hz DC-block HPF, 19.5 kHz LPF, all Q 0.707, RBJ), the time-domain residual is their phase rotation,
and the persistent F1 difference is float32 round-off of those low-frequency biquads.
Test: filter the NAM Core reference through the float64 cascade; the residual must collapse (<= -50 dB)."""
import json, math, sys
from pathlib import Path
import numpy as np
from scipy import signal
from scipy.io import wavfile
run = Path(sys.argv[1]); SR = 48000; SKIP = 12000
rd = lambda f: wavfile.read(f)[1].astype(np.float64)
def sos(fc, kind, q=0.707):
    w0 = 2*math.pi*fc/SR; cw, sw = math.cos(w0), math.sin(w0); al = sw/(2*q); a0 = 1+al
    b = [(1+cw)/2, -(1+cw), (1+cw)/2] if kind == 'hp' else [(1-cw)/2, 1-cw, (1-cw)/2]
    return [b[0]/a0, b[1]/a0, b[2]/a0, 1, -2*cw/a0, (1-al)/a0]
CASC = np.array([sos(14, 'hp'), sos(18, 'hp'), sos(19500, 'lp')])
w = np.array([20, 31, 41, 55, 62, 100, 200, 1000, 10000])
_, H = signal.sosfreqz(CASC, worN=w, fs=SR)
print('cascade response:', *[f'{f}Hz {20*np.log10(abs(h)):.2f}dB {np.degrees(np.angle(h)):+.1f}deg' for f, h in zip(w, H)])
res = json.loads((run/'results.json').read_text())
r = lambda a, b: 20*np.log10(np.sqrt(np.mean((a[SKIP:]-b[SKIP:])**2))/np.sqrt(np.mean(b[SKIP:]**2)))
rows = []
for short, name, info in res['models']:
    for inp in ('A01', 'B02'):
        p = run/f'{short}_{inp}_'
        raw = rd(str(p)+'raw.wav'); neu = rd(str(p)+'neutral.wav'); nn = rd(str(p)+'nonorm.wav')
        kv = info['kv_'+inp]; sc = 10**(np.clip(-18-float(kv['loudness_db']), -24, 24)/20) if kv['has_loudness'] == '1' else 1.0
        ref = signal.sosfilt(CASC, raw)
        rows.append((short, inp, r(neu, raw*sc), r(neu, ref*sc), r(nn, raw), r(nn, ref)))
print('model    in   B1 raw-ref   B1 filtered-ref   D3 raw-ref   D3 filtered-ref   (dB rel. rms)')
for s, i, a, b, c, d in rows:
    print(f'{s} {i}  {a:8.1f}  {b:8.1f}   {c:8.1f}  {d:8.1f}')
print('worst filtered B1', max(x[3] for x in rows), 'worst filtered D3', max(x[5] for x in rows))

# ---- step 2: the engine also runs a 14 Hz HPF BEFORE the NAM (preTightHpf). Chain: HPF14 -> NAM -> x scale -> HPF18 -> LPF19.5k
import subprocess
PROBE = Path('build/buzzrig_nam_probe')
POOL = Path.home()/'Library/Soundshed Guitar/data/v1/resources/content/factory-archives/Preset-Pack-Vol.-1'
files = {}
import hashlib
for f in POOL.glob('*.nam'):
    files.setdefault(hashlib.sha256(f.read_bytes()).hexdigest()[:8], f)
PRE = np.array([sos(14, 'hp')]); POST = np.array([sos(18, 'hp'), sos(19500, 'lp')])
print('\nfull chain model: HPF14 -> NAM -> scale -> HPF18 -> LPF19.5k')
out2 = []
for short, name, info in res['models']:
    for inp in ('A01', 'B02'):
        p = run/f'{short}_{inp}_'
        x = rd(str(run/f'in_{inp}.wav'))
        xf = signal.sosfilt(PRE, x)
        tmp = run/f'pre_{short}_{inp}.wav'; wavfile.write(tmp, SR, xf.astype(np.float32))
        subprocess.run([str(PROBE), 'rawonly', '--model', str(files[short]), '--in', str(tmp), '--out-prefix', str(run/f'pre_{short}_{inp}_')], check=True, capture_output=True)
        y = rd(str(run/f'pre_{short}_{inp}_raw.wav'))
        kv = info['kv_'+inp]; sc = 10**(np.clip(-18-float(kv['loudness_db']), -24, 24)/20) if kv['has_loudness'] == '1' else 1.0
        neu = rd(str(p)+'neutral.wav'); nn = rd(str(p)+'nonorm.wav')
        ref = signal.sosfilt(POST, y)
        out2.append((short, inp, r(neu, ref*sc), r(nn, ref)))
        print(f'{short} {inp}  B1-chain {out2[-1][2]:7.1f}  D3-chain {out2[-1][3]:7.1f}')
print('worst chain B1', max(o[2] for o in out2), 'worst chain D3', max(o[3] for o in out2))
