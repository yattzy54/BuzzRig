#!/usr/bin/env python3
"""DRT on S3 (pedal_21_<dist>_<filter>) fundamentals vs reference + drt_mid DI spectra. usage: drt_s3.py BIN [env DRT_TUNE]"""
import csv, os, subprocess, sys
from pathlib import Path
import numpy as np, soundfile as sf
G = Path('/Users/mamontov/Nextcloud/BuzzOuter/ReaperProjects/Pitch/docs/archive')
RAW = G / 'v2/runs/2026-12-19-v2/raw/reference'; SYN = G / 'v2/inputs/synthetic'; SR = 48000
sys.path.insert(0, str(G / 'v2/ab-verification')); import chains_ab as C
W = Path('/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/w/d'); W.mkdir(parents=True, exist_ok=True)
BIN = sys.argv[1]; env = dict(os.environ)
if len(sys.argv) > 2: env['DRT_TUNE'] = sys.argv[2]
def run(inp, out, d, flt, lvl=5):
    return subprocess.Popen([BIN, '--in', str(inp), '--out', str(out), '--all-off', '--compensate-latency', '--quiet', '--tail-sec', '0',
                             '--set', 'preFxSecOn=1', '--set', 'drtOn=1', '--set', f'drtDist={d}', '--set', f'drtFilter={flt}', '--set', f'drtLevel={lvl}'],
                            env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
cases = [('0', '0.5'), ('0.5', '0.5'), ('1', '0.5'), ('0.5', '0'), ('0.5', '1')]
P = []
for d, f in cases: P.append(run(SYN / 'S3.wav', W / f's3_{d}_{f}.wav', float(d) * 10, float(f) * 10))
for a in ('A04', 'A01'): P.append(run(C.IN / f'DI_{a}.wav', W / f'di_{a}.wav', 5, 5))
for p in P: p.wait()
def rd(p): x, _ = sf.read(str(p), always_2d=True); return x[:, 0]
seg = [(int(r['start_sample']), int(r['end_sample']), r['description']) for r in csv.DictReader(open(SYN / 'segments.csv'))
       if r['input'] == 'S3' and r['description'].startswith('[')]
def lv(x, a_, b, f0):
    m = (a_ + b) // 2; y = x[m - SR // 4:m + SR // 4]; t = np.arange(len(y)) / SR
    return 20 * np.log10(2 * abs(np.mean(y * np.exp(-2j * np.pi * f0 * t))) / np.sqrt(2) + 1e-12)
allD = []
for d, f in cases:
    ref = rd(RAW / f'pedal_21_{d}_{f}.wav'); o = rd(W / f's3_{d}_{f}.wav')
    res = {}
    for a_, b, dd in seg:
        f0 = float(dd[1:dd.index(']')]); L = dd.split('] ')[1].split()[0]; res[(f0, L)] = lv(o, a_, b, f0) - lv(ref, a_, b, f0)
    allD += list(res.values())
    print(f'S3 d{d} f{f}: ' + ' '.join(f'{fr:g}:' + '/'.join(f'{res[(fr, L)]:+.1f}' for L in ('-60', '-36', '-18', '-6')) for fr in (55, 110, 220, 1000, 4000)))
print(f'S3 rms|Δ| {np.sqrt(np.mean(np.square(allD))):.2f} max {np.max(np.abs(allD)):.1f}')
TH = [63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000]
def spec(x):
    fq = np.fft.rfftfreq(8192, 1 / SR); acc = np.zeros(len(fq)); n = 0; w = np.hanning(8192)
    for i in range(0, len(x) - 8192, 4096): acc += np.abs(np.fft.rfft(x[i:i + 8192] * w)) ** 2; n += 1
    acc /= n; return np.array([10 * np.log10(acc[(fq >= b * 2 ** (-1 / 6)) & (fq < b * 2 ** (1 / 6))].sum() + 1e-30) for b in TH])
for a in ('A04', 'A01'):
    ref = rd(RAW / f'drt_mid_{a}.wav'); o = rd(W / f'di_{a}.wav')
    k, _ = C.lag_ms(ref[:, None].repeat(2, 1), o[:, None].repeat(2, 1)); o = np.roll(o, -k) if k > 0 else np.concatenate([np.zeros(-k), o])
    n = min(len(ref), len(o)); ref, o = ref[:n], o[:n]
    dr = 10 * np.log10(np.mean(o ** 2) / np.mean(ref ** 2)); g = 10 ** (-dr / 20)
    dd = spec(o * g) - spec(ref)
    print(f'DI {a} ΔRMS {dr:+.2f} | ' + ' '.join(f'{b}:{v:+.1f}' for b, v in zip(TH, dd) if b in (63, 100, 160, 250, 400, 630, 1000, 1600, 2500, 4000)))
