#!/usr/bin/env python3
"""04-sub-c musical-behaviour measurements through the full BuzzRig processor (buzzrig_render).

Usage (repo root, NumPy/SciPy needed):
    python3 04-sub-c.py RENDER_BIN RUN_DIR > 04-sub-c-musical.txt

Criteria fixed BEFORE the first run (engineering gates, not derived from a competitor; they do not replace listening):
  G1 attack   : median over onsets of the attack-to-sustain ratio (peak in 0..30 ms / RMS in 100..400 ms after onset)
                changes by no more than -1.5 dB at Sub 50 % and -3 dB at Sub 100 % relative to Sub 0 %.
  G2 headroom : peak |x| < 1.0 (no full-scale sample) at Sub 100 %, Out Trim 0 dB, OCT off, on every input.
  G3 ghosting : 100..300 ms after a note has ended (input envelope -30 dB below its peak), the sub component is not
                louder than the main component by more than 6 dB (median over offsets) at Sub 100 %.
  G4 OCT stack: with OCT on (dry 100, -1 100 %, -2 0 %) peak stays < 1.0 at Sub 100 %; the 20..70 Hz RMS growth caused
                by Sub 100 % is reported (no threshold: this is what the ear has to judge).
Settings: Advanced engine, Chug 50 %, Low Cut 85 Hz, Focus 145 Hz Tight, Trim 0; everything else off; 48 kHz, block 512.
"""
import subprocess
import sys
from pathlib import Path

import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, sosfilt

render, run = Path(sys.argv[1]), Path(sys.argv[2])
run.mkdir(parents=True, exist_ok=True)
archive = Path('docs/archive')
inputs = {
    'tc05_low': archive / 'thall-chug-tc05/inputs/tc05_chug_in.wav',
    'DI_A01': archive / 'v2/ab-verification/work/in/DI_A01.wav',
    'DI_B01': archive / 'v2/ab-verification/work/in/DI_B01.wav',
    'DI_A04': archive / 'v2/ab-verification/work/in/DI_A04.wav',
}
SR = 48000


def read(path):
    sr, x = wavfile.read(path)
    if np.issubdtype(x.dtype, np.integer):
        x = x.astype(np.float64) / (2 ** (x.dtype.itemsize * 8 - 1))
    x = x.astype(np.float64)
    return sr, (x if x.ndim == 1 else x[:, 0])


def db(v):
    return 20 * np.log10(max(v, 1e-12))


def do_render(name, src, tag, sets):
    dest = run / f'{name}_{tag}.wav'
    if not dest.exists():
        cmd = [str(render), '--in', str(src), '--out', str(dest), '--all-off', '--block', '512', '--quiet']
        for s in sets:
            cmd += ['--set', s]
        subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return read(dest)[1]


def smooth_env(x, ms):
    n = max(1, int(SR * ms / 1000))
    return np.sqrt(np.convolve(x * x, np.ones(n) / n, mode='same'))


def detect(x):
    """Onsets and offsets from the input: 5 ms RMS rising 3x over 80 ms earlier, refractory 150 ms."""
    e5 = smooth_env(x, 5)
    back = int(0.08 * SR)
    ons, last = [], -10 ** 9
    thr = 10 ** (-45 / 20)
    cand = np.where((e5[back:] > 3 * e5[:-back] + 1e-9) & (e5[back:] > thr))[0] + back
    for i in cand:
        if i - last > int(0.15 * SR):
            ons.append(i)
            last = i
    e20 = smooth_env(x, 20)
    offs = []
    for k, o in enumerate(ons):
        end = ons[k + 1] if k + 1 < len(ons) else len(x) - int(0.4 * SR)
        seg = e20[o:end]
        if len(seg) < int(0.5 * SR):
            continue
        pk = seg[: int(0.1 * SR)].max()
        below = np.where(seg[int(0.1 * SR):] < pk * 10 ** (-30 / 20))[0]
        if len(below):
            offs.append(o + int(0.1 * SR) + below[0])
    return ons, offs


def attack_ratio(y, o):
    a = np.abs(y[o: o + int(0.03 * SR)]).max()
    s = np.sqrt(np.mean(y[o + int(0.1 * SR): o + int(0.4 * SR)] ** 2)) + 1e-12
    return db(a / s)


def band_rms(x, lo, hi):
    sos = butter(4, [lo, hi], btype='band', fs=SR, output='sos')
    return np.sqrt(np.mean(sosfilt(sos, x) ** 2))


base = ['chugAdv_engine=1', 'chugAdv_chug=50', 'chugAdv_low_cut=85', 'chugAdv_focus_freq=145', 'chugAdv_mode=Tight']
oct_on = ['pitchSecOn=1', 'octOn=1', 'octDry=100', 'oct1=100', 'oct2=0']
verdict = []
print('04-sub-c musical measurements; render', render, ' SR', SR, 'block 512')
for name, src in inputs.items():
    x = read(src)[1]
    ons, offs = detect(x)
    out = {m: do_render(name, src, f's{m}', base + [f'chugAdv_sub_mix={m}']) for m in (0, 50, 100)}
    oc = {m: do_render(name, src, f'oct_s{m}', base + [f'chugAdv_sub_mix={m}'] + oct_on) for m in (0, 100)}
    n = min(len(v) for v in list(out.values()) + list(oc.values()))
    out = {k: v[:n] for k, v in out.items()}
    oc = {k: v[:n] for k, v in oc.items()}
    lat = 116  # Transpose 58 + Chug 58 at 48 kHz, identical in all configs (OCT adds its own 58 for the OCT renders)
    print(f'\n== {name}: {len(x) / SR:.1f} s, onsets {len(ons)}, offsets {len(offs)}')
    for m in (0, 50, 100):
        y = out[m]
        print(f'  Sub {m:3d}%: peak {db(np.abs(y).max()):7.2f} dBFS  RMS {db(np.sqrt(np.mean(y * y))):7.2f} dBFS'
              f'  full-scale samples {int(np.sum(np.abs(y) >= 1.0))}')
    ar0 = np.array([attack_ratio(out[0], o + lat) for o in ons])
    for m, lim in ((50, -1.5), (100, -3.0)):
        arm = np.array([attack_ratio(out[m], o + lat) for o in ons])
        d = arm - ar0
        med = float(np.median(d))
        print(f'  G1 attack/sustain change, Sub {m}%: median {med:+.2f} dB  p10 {np.percentile(d, 10):+.2f}  worst {d.min():+.2f}  (gate {lim})')
        verdict.append((f'G1 {name} Sub{m}', med >= lim))
    sub = out[100] - out[0]
    main = out[0]
    ghost = []
    for o in offs:
        a, b = o + lat + int(0.1 * SR), o + lat + int(0.3 * SR)
        if b < n:
            ghost.append(db(np.sqrt(np.mean(sub[a:b] ** 2))) - db(np.sqrt(np.mean(main[a:b] ** 2))))
    if ghost:
        print(f'  G3 sub-minus-main level 100..300 ms after note end: median {np.median(ghost):+.2f} dB  p90 {np.percentile(ghost, 90):+.2f}  max {max(ghost):+.2f}  ({len(ghost)} notes; gate median <= +6)')
        verdict.append((f'G3 {name}', np.median(ghost) <= 6.0))
    verdict.append((f'G2 {name}', np.abs(out[100]).max() < 1.0))
    low0, low100 = band_rms(out[0], 30, 130), band_rms(out[100], 30, 130)
    print(f'  30..130 Hz RMS: Sub 0 {db(low0):.2f} dBFS -> Sub 100 {db(low100):.2f} dBFS ({db(low100) - db(low0):+.2f} dB)')
    for m in (0, 100):
        y = oc[m]
        print(f'  OCT on, Sub {m:3d}%: peak {db(np.abs(y).max()):7.2f} dBFS  20..70 Hz RMS {db(band_rms(y, 20, 70)):7.2f} dBFS')
    print(f'  G4 OCT stack: 20..70 Hz growth from Sub 100 % {db(band_rms(oc[100], 20, 70)) - db(band_rms(oc[0], 20, 70)):+.2f} dB')
    verdict.append((f'G4 {name}', np.abs(oc[100]).max() < 1.0))

print('\nGate summary')
for k, v in verdict:
    print(f'  {"PASS" if v else "FAIL"}  {k}')
print(f'{sum(v for _, v in verdict)}/{len(verdict)} PASS')
