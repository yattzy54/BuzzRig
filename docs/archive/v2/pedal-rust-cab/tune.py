#!/usr/bin/env python3
"""RST tuning probe. usage: tune.py BIN [RST_TUNE-string|-] [--cab PRESET] [--set id=v]..."""
import csv, os, subprocess, sys
from pathlib import Path
import numpy as np, soundfile as sf
from scipy.signal import fftconvolve
G = Path('/Users/mamontov/Nextcloud/BuzzOuter/ReaperProjects/Pitch/docs/archive')
sys.path.insert(0, str(G / 'v2/ab-verification'))
import chains_ab as C
W = Path('/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/w/t'); W.mkdir(parents=True, exist_ok=True)
a = sys.argv[1:]; BIN = a[0]; tune = a[1] if len(a) > 1 else '-'
extra = a[2:]
env = dict(os.environ)
if tune != '-': env['RST_TUNE'] = tune
else: env.pop('RST_TUNE', None)
C.BIN = BIN
RAW = C.REF; SYN = G / 'v2/inputs/synthetic'; SR = 48000
tag = str(abs(hash((tune, tuple(extra)))) % 10**8)
def run(inp, out, params, ex=()):
    cmd = [BIN, '--in', str(inp), '--out', str(out), '--all-off', '--compensate-latency', '--quiet', '--tail-sec', '0']
    for k, v in params.items():
        if not k.startswith('_'): cmd += ['--set', f'{k}={v:g}']
    cmd += list(ex) + extra
    return subprocess.Popen(cmd, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
base = dict(ampSecOn=1, ampChannel=1, ampGain=5, ampBass=5, ampMid=5, ampTreble=5, ampPresence=5, ampDepth=5, ampMaster=5, eqSecOn=0, cabSecOn=0)
procs = []
s3o = W / f's3_{tag}.wav'; procs.append(run(SYN / 'S3.wav', s3o, base))
cases = [c for c in C.load_cases() if c['chain'] == 'pedal']
jobs = []
for c in cases:
    t = f"{c['chain']}_{c['input']}"
    gin = W / f'gin_{t}.wav'
    if not gin.exists(): sf.write(gin, C.load(C.REA / f'goj_fx_{t}.wav').astype(np.float32), SR, subtype='FLOAT')
    _, amp = C.split(dict(c['ours']))
    o1 = W / f'amp_{t}_{tag}.wav'; procs.append(run(gin, o1, dict(C.fixed_path_params(amp), cabSecOn=0)))
    o2 = W / f'ac_{t}_{tag}.wav'; procs.append(run(gin, o2, C.fixed_path_params(amp), ['--cab-preset', 'A=1']))
    jobs.append((c, o1, o2))
for p in procs: p.wait()
def rd(p): x, _ = sf.read(str(p), always_2d=True); return x
# S3
ref = rd(RAW / 'amp_1_gain_0.5.wav')[:, 0]; o = rd(s3o)[:, 0]; s3o.unlink()
seg = [(int(r['start_sample']), int(r['end_sample']), r['description']) for r in csv.DictReader(open(SYN / 'segments.csv'))
       if r['input'] == 'S3' and r['description'].startswith('[')]
def lv(x, a_, b, f0):
    m = (a_ + b) // 2; y = x[m - SR // 4:m + SR // 4]; t = np.arange(len(y)) / SR
    return 20 * np.log10(2 * abs(np.mean(y * np.exp(-2j * np.pi * f0 * t))) / np.sqrt(2) + 1e-12)
res = {}
for a_, b, d in seg:
    f0 = float(d[1:d.index(']')]); L = d.split('] ')[1].split()[0]; res[(f0, L)] = lv(o, a_, b, f0) - lv(ref, a_, b, f0)
print('S3 Δ  ' + ' '.join(f'{f:g}:' + '/'.join(f'{res[(f, L)]:+.1f}' for L in ('-60', '-48', '-36', '-24', '-12')) for f in (55, 110, 220, 1000, 4000)))
sat = [res[k] for k in res if float(k[1]) >= -24 and k[0] < 4000]
print(f'      sat(≥-24,≤1k) rms {np.sqrt(np.mean(np.square(sat))):.2f}')
TH = [63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000]
def spec(x):
    f = np.fft.rfftfreq(8192, 1 / SR); acc = np.zeros(len(f)); n = 0; w = np.hanning(8192)
    for i in range(0, len(x) - 8192, 4096): acc += np.abs(np.fft.rfft(x[i:i + 8192] * w)) ** 2; n += 1
    acc /= max(n, 1); return np.array([10 * np.log10(acc[(f >= b * 2 ** (-1 / 6)) & (f < b * 2 ** (1 / 6))].sum() + 1e-30) for b in TH])
def cmp(nm, ref, cand):
    k, _ = C.lag_ms(ref, cand); cand = C.shift(cand, k); n = min(len(ref), len(cand)); ref, cand = ref[:n], cand[:n]
    lr, lc = C.lufs(ref), C.lufs(cand); g = 10 ** (-(lc - lr) / 20); d = spec(cand.mean(1) * g) - spec(ref.mean(1))
    print(f'  {nm:16s} ΔLUFS {lc - lr:+6.2f} ' + ' '.join(f'{b}:{v:+.1f}' for b, v in zip(TH, d) if b in (63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 1000, 2000, 4000)))
    return lc - lr, d
MUS = []
xg = rd(RAW / 's3_micL_rst_dynamic57.wav'); irg = xg[48000 - 16:48000 + 24000, 0] / 10 ** (-18 / 20)
for c, o1, o2 in jobs:
    ref = C.load(c['ref_full']); y = rd(o1); o1.unlink(); y2 = rd(o2); o2.unlink()
    z = np.stack([fftconvolve(y[:, i], irg)[:len(y)] for i in range(2)], 1)
    cmp(f"{c['input']} amp⊗gojD57", ref, z); MUS.append(cmp(f"{c['input']} amp+Rust", ref, y2))
d = np.concatenate([m[1][:17] for m in MUS])
small = [res[(f, L)] for f in (55, 110, 220, 1000) for L in ('-60', '-48', '-36')]
print(f'SCORE music_rms {np.sqrt(np.mean(d**2)):.2f} low63-125 {np.mean([m[1][:4].mean() for m in MUS]):+.2f} mid250-500 {np.mean([m[1][6:10].mean() for m in MUS]):+.2f} '
      f's3small_rms {np.sqrt(np.mean(np.square(small))):.2f} 55sm {res[(55.0,"-48")]:+.1f}/{res[(55.0,"-36")]:+.1f} sat {np.sqrt(np.mean(np.square(sat))):.2f} '
      f'lufs {MUS[0][0]:+.2f}/{MUS[1][0]:+.2f}')
