#!/usr/bin/env python3
"""«Чистый»: effect part (Chorus+Delay+Reverb after fixed CLN amp+cab) ours vs Gojira (goj_fx_clean_stereo_*), per-block contribution.
usage: fx_clean.py BIN [--set id=v ...]"""
import sys, subprocess, json
from pathlib import Path
import numpy as np, soundfile as sf
G = Path('/Users/mamontov/Nextcloud/BuzzOuter/ReaperProjects/Pitch/docs/archive')
sys.path.insert(0, str(G / 'v2/ab-verification')); import chains_ab as C
W = Path('/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/w/fx'); W.mkdir(parents=True, exist_ok=True)
BIN = sys.argv[1]; EXTRA = sys.argv[2:]
C.BIN = BIN
cases = [c for c in json.load(open(G / 'v2/ab-verification/cases.json')) if c['chain'] == 'clean_stereo']
TH = [63, 125, 250, 500, 1000, 2000, 4000, 8000]
def spec(x):
    f = np.fft.rfftfreq(8192, 1 / C.SR); acc = np.zeros(len(f)); n = 0; w = np.hanning(8192)
    for i in range(0, len(x) - 8192, 4096): acc += np.abs(np.fft.rfft(x[i:i + 8192] * w)) ** 2; n += 1
    acc /= n; return np.array([10 * np.log10(acc[(f >= b * 2 ** -.5) & (f < b * 2 ** .5)].sum() + 1e-30) for b in TH])
def sm(x): return 10 * np.log10(np.mean((x[:, 0] - x[:, 1]) ** 2) / np.mean((x[:, 0] + x[:, 1]) ** 2) + 1e-30)
for c in cases:
    fx, _ = C.split(c['ours']); fx = {k: v for k, v in fx.items() if not k.startswith('_')}
    pre = C.FIX / f"pre_clean_{c['input']}.wav"
    gr = C.load(C.REA / f"goj_fx_clean_stereo_{c['input']}.wav")
    vars_ = {'all': {}, '-chr': {'chrOn': 0}, '-dly': {'dlyOn': 0}, '-rev': {'revOn': 0}, 'chr': {'dlyOn': 0, 'revOn': 0},
             'dly': {'chrOn': 0, 'revOn': 0}, 'rev': {'chrOn': 0, 'dlyOn': 0}, 'dry': {'chrOn': 0, 'dlyOn': 0, 'revOn': 0}}
    L = {}
    print(f"== {c['input']}  goj S/M {sm(gr):+.1f} dB")
    for nm, ov in vars_.items():
        out = W / f"{c['input']}_{nm}.wav"
        C.br(pre, out, dict(fx, stereoIn=1, _bpm=120, **ov), EXTRA); y = C.load(out)
        k, _ = C.lag_ms(gr, y); y = C.shift(y, k); n = min(len(gr), len(y))
        L[nm] = C.lufs(y[:n]); lg = C.lufs(gr[:n])
        g = 10 ** (-(L[nm] - lg) / 20); d = spec(y[:n].mean(1) * g) - spec(gr[:n].mean(1))
        print(f"  {nm:5s} LUFS {L[nm]:7.2f}  Δ vs goj {L[nm] - lg:+5.2f}  S/M {sm(y[:n]):+6.1f} | " + ' '.join(f'{b}:{v:+.1f}' for b, v in zip(TH, d)))
    print(f"  goj wet gain over dry: {lg - L['dry']:+.2f} LU; ours all−dry {L['all'] - L['dry']:+.2f}; "
          f"ours contribution: chr {L['all'] - L['-chr']:+.2f} dly {L['all'] - L['-dly']:+.2f} rev {L['all'] - L['-rev']:+.2f}; "
          f"alone over dry: chr {L['chr'] - L['dry']:+.2f} dly {L['dly'] - L['dry']:+.2f} rev {L['rev'] - L['dry']:+.2f}")
