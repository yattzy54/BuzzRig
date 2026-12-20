#!/usr/bin/env python3
"""S3 tones (55/110/220/1000 Hz x levels) through RST amp (no cab): fundamental dBFS ref vs ours.
usage: s3_rst.py BIN [--case amp_1_gain_0.5|amp_cab_1_central] [--set id=v ...]"""
import csv, subprocess, sys
from pathlib import Path
import numpy as np, soundfile as sf
G = Path('/Users/mamontov/Nextcloud/BuzzOuter/ReaperProjects/Pitch/docs/archive')
RAW = G / 'v2/runs/2026-12-19-v2/raw/reference'; SYN = G / 'v2/inputs/synthetic'; SR = 48000
W = Path('/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/w')
a = sys.argv[1:]; BIN = a[0]; case = 'amp_1_gain_0.5'; extra = []
i = 1
while i < len(a):
    if a[i] == '--case': case = a[i+1]; i += 2
    else: extra.append(a[i]); i += 1
base = dict(ampSecOn=1, ampChannel=1, ampGain=5, ampBass=5, ampMid=5, ampTreble=5, ampPresence=5, ampDepth=5, ampMaster=5, eqSecOn=0)
if case == 'amp_1_gain_0.5': base.update(cabSecOn=0)
else:
    base.update(cabSecOn=1, cabAOn=1, cabBOn=0, cabAMicPos=0.3, cabAMicDist=0, cabALevel=0, ampCabLink=0); extra += ['--cab-preset', 'A=1']
out = W / f's3_{case}_{abs(hash(" ".join(extra)))%10**6}.wav'
cmd = [BIN, '--in', str(SYN/'S3.wav'), '--out', str(out), '--all-off', '--compensate-latency', '--quiet']
for k, v in base.items(): cmd += ['--set', f'{k}={v:g}']
cmd += extra
subprocess.run(cmd, check=True, capture_output=True)
def rd(p): x, sr = sf.read(str(p), always_2d=True); return x[:, 0]
ref, o = rd(RAW/f'{case}.wav'), rd(out); out.unlink()
seg = [(int(r['start_sample']), int(r['end_sample']), r['description']) for r in csv.DictReader(open(SYN/'segments.csv'))
       if r['input'] == 'S3' and r['description'].startswith('[')]
def lv(x, a_, b, f0):
    m = (a_+b)//2; y = x[m-SR//4:m+SR//4]; t = np.arange(len(y))/SR
    return 20*np.log10(2*abs(np.mean(y*np.exp(-2j*np.pi*f0*t)))/np.sqrt(2)+1e-12)
res = {}
for a_, b, d in seg:
    f0 = float(d[1:d.index(']')]); L = d.split('] ')[1].split()[0]
    res[(f0, L)] = (lv(ref, a_, b, f0), lv(o, a_, b, f0))
fs = sorted({k[0] for k in res}); Ls = sorted({k[1] for k in res}, key=float)
print(f'{case}  Δ fundamental (ours-ref) dB; ref dBFS in ()')
print('lvl   ' + ''.join(f'{f:>16g}' for f in fs))
for L in Ls:
    print(f'{L:>5} ' + ''.join(f'{res[(f,L)][1]-res[(f,L)][0]:+7.1f} ({res[(f,L)][0]:6.1f})' for f in fs))
