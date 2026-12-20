#!/usr/bin/env python3
"""Split the Amp+Cab level difference vs Gojira X into amp-only and cab-only parts.
  amp-only : S2_-18 (stage 3, Cab off), Gojira Output 0.25/0.75 -> 0.5 (0 dB) by the measured law
             dB = -60 + 72*x^(1/3.8) (0.25 -> -10.0, 0.5 -> 0, 0.75 -> +6.75 dB);
  cab-only : S1 through Dynamic 57 @ pos 0.3 / dist 0 (stage 3 mic cases) vs our built-in presets 0..3.
usage: amp_cab_split.py BIN WORKDIR [--set id=v ...]   (extra sets are applied to amp-only renders)"""
import subprocess, sys
from pathlib import Path
import numpy as np, soundfile as sf

G = Path(__file__).resolve().parents[2]
RAW = G / 'v2/runs/2026-12-19-v2/raw/reference'
SYN = G / 'v2/inputs/synthetic'
BIN, W = sys.argv[1], Path(sys.argv[2]); W.mkdir(parents=True, exist_ok=True)
EXTRA = sys.argv[3:]
OCT = [63, 125, 250, 500, 1000, 2000, 4000, 8000]
law = lambda x: -60 + 72 * x ** (1 / 3.8)


def rd(p):
    x, sr = sf.read(str(p), always_2d=True); return x[:, 0]


def rms(x):
    return 20 * np.log10(np.sqrt(np.mean(x ** 2)) + 1e-12)


def octs(x):
    X = np.abs(np.fft.rfft(x)) ** 2; f = np.fft.rfftfreq(len(x), 1 / 48000)
    return np.array([10 * np.log10(X[(f >= b / 2 ** .5) & (f < b * 2 ** .5)].sum() + 1e-30) for b in OCT])


def render(inp, out, sets):
    cmd = [BIN, '--in', str(inp), '--out', str(out), '--all-off', '--compensate-latency', '--quiet']
    for s in sets:
        cmd += ['--set', s]
    cmd += EXTRA if 'ampSecOn=1' in sets else []
    subprocess.run(cmd, check=True, capture_output=True)
    return rd(out)


print('AMP ONLY (S2_-18, all knobs noon, Cab off)   ref@Output0.5   ours   delta')
for name, ch, case in (('CLN', 0, 's3_cln_knob40'), ('RST', 1, 's3_rst_knob48'), ('HOT', 2, 's3_hot_knob56')):
    r25, r75 = rms(rd(RAW / f'{case}_0.25.wav')), rms(rd(RAW / f'{case}_0.75.wav'))
    ref = np.mean([r25 - law(.25), r75 - law(.75)])
    o = rms(render(SYN / 'S2_-18.wav', W / f'amp_{name}.wav', ['ampSecOn=1', f'ampChannel={ch}', 'ampGain=5', 'ampBass=5', 'ampMid=5',
                    'ampTreble=5', 'ampPresence=5', 'ampDepth=5', 'ampMaster=5', 'ampBright=0', 'cabSecOn=0', 'eqSecOn=0']))
    print(f'  {name}: {ref:7.2f} {o:7.2f} {o - ref:+6.2f}   (law check 0.25/0.75 -> {r25 - law(.25):.2f}/{r75 - law(.75):.2f})')

print('CAB ONLY (S1 impulse -18 dBFS, pos 0.3 dist 0): IR energy 80 Hz-8 kHz and octave diffs vs Dynamic 57 (CLN/RST/HOT)')
band = lambda x: 10 * np.log10(sum(10 ** (v / 10) for b, v in zip(OCT, octs(x)) if 80 <= b <= 8000))
refs = {k: rd(RAW / f's3_micL_{k}_dynamic57.wav') for k in ('cln', 'rst', 'hot')}
for k, x in refs.items():
    print(f'  ref {k}: full {rms(x):7.2f}  80-8k {band(x):7.2f}  oct ' + ' '.join(f'{v:6.1f}' for v in octs(x)))
for pr in range(4):
    out = W / f'cab_{pr}.wav'
    subprocess.run([BIN, '--in', str(SYN / 'S1.wav'), '--out', str(out), '--all-off', '--compensate-latency', '--quiet', '--cab-preset', f'A={pr}',
                    '--set', 'cabSecOn=1', '--set', 'cabAOn=1', '--set', 'cabBOn=0', '--set', 'cabAMicPos=0.3', '--set', 'cabAMicDist=0',
                    '--set', 'cabALevel=0', '--set', 'cabAPan=0', '--set', 'cabAPhase=0', '--set', 'ampCabLink=0'], check=True, capture_output=True)
    y = rd(out)
    print(f'  ours preset {pr}: full {rms(y):7.2f}  80-8k {band(y):7.2f}  vs hot {band(y) - band(refs["hot"]):+5.2f}  oct-diff(hot) ' +
          ' '.join(f'{v:+6.1f}' for v in octs(y) - octs(refs['hot'])))
