"""TC-07: knob ramps on a held note, return to bypass, start after reset vs settled.

usage: uv run --with numpy python transient.py RENDERER OUT_DIR
"""
import csv
import sys
from pathlib import Path

import numpy as np

from common import HERE, SR, read_wav, render, write_wav

renderer, out = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
out.mkdir(parents=True, exist_ok=True)
work = out / 'work'; work.mkdir(exist_ok=True)
inp = HERE / 'inputs'; inp.mkdir(exist_ok=True)


def hp(x, fc):
    n = 1 << int(np.ceil(np.log2(len(x) + 8192)))
    X = np.fft.rfft(x, n); f = np.fft.rfftfreq(n, 1 / SR)
    return np.fft.irfft(X / np.sqrt(1 + (fc / np.maximum(f, 1e-3)) ** 16), n)[:len(x)]


def db(v):
    return 20 * np.log10(max(v, 1e-12))


# ---- 1. held note, knob automation ------------------------------------------------------
T = 7.0
t = np.arange(int(T * SR)) / SR
held = np.zeros_like(t)
for k, a in enumerate([1.0, 0.5, 0.33, 0.25, 0.2], 1):  # E1 + 4 harmonics, all < 250 Hz
    held += a * np.sin(2 * np.pi * 41.2034 * k * t + 0.4 * k)
env = np.minimum(1, t / 0.01) * np.minimum(1, (T - t) / 0.05)
held *= 10 ** (-12 / 20) / np.max(np.abs(held)) * env
stereo = np.stack([held, 0.7 * np.roll(held, 37)], 1)  # different L/R to see the link
write_wav(inp / 'tc07_held.wav', held)
write_wav(inp / 'tc07_held_stereo.wav', stereo)

ENVS = {
    'slow_0_100_0': 'chug=0:0:1,1:0,2:100:1,3:100,4:0:1',
    'fast_0_100_0': 'chug=0:0:1,1:0,1.05:100:1,3:100,3.05:0:1',
    'steps_5pct': 'chug=' + ','.join(f'{1 + 0.1 * i:.2f}:{5 * i}:1' for i in range(21))
                  + ',3.2:100:1,' + ','.join(f'{3.2 + 0.1 * i:.2f}:{100 - 5 * i}:1' for i in range(1, 21)),
}
rows = []
for src in ('tc07_held.wav', 'tc07_held_stereo.wav'):
    for blk in (64, 512, 1024):
        byp = render(renderer, inp / src, work / f'byp_{blk}.wav', chug=0, extra=['--block', str(blk)])
        for name, e in ENVS.items():
            y = render(renderer, inp / src, work / f'{name}_{blk}.wav',
                       extra=['--block', str(blk), '--automate-env', e])
            d = y - byp
            # Last 0 % point of each envelope (+150 ms for the 10 ms smoothing to fall below 1e-4).
            zero_from = {'slow_0_100_0': 4.0, 'fast_0_100_0': 3.05, 'steps_5pct': 5.2}[name] + 0.15
            z = int(zero_from * SR)
            hf = hp(y[0], 400.0)  # source has nothing above 206 Hz: this is the artefact level
            hf_ref = hp(byp[0], 400.0)
            rows.append(dict(source=src, block=blk, envelope=name,
                             max_abs_diff_after_zero=float(np.max(np.abs(d[:, z:]))),
                             zero_from_s=zero_from,
                             hf400_peak_dbfs=round(db(np.max(np.abs(hf[SR // 2:-SR // 2]))), 2),
                             hf400_bypass_peak_dbfs=round(db(np.max(np.abs(hf_ref[SR // 2:-SR // 2]))), 2),
                             max_step=round(float(np.max(np.abs(np.diff(y[0])))), 5),
                             max_step_bypass=round(float(np.max(np.abs(np.diff(byp[0])))), 5),
                             lr_equal=int(np.array_equal(y[0], y[1])) if src == 'tc07_held.wav' else ''))
            if blk == 512 and src == 'tc07_held.wav':
                np.save(work / f'{name}.npy', y[0])
with open(out / 'held-automation.csv', 'w', newline='') as fh:
    w = csv.DictWriter(fh, fieldnames=rows[0].keys()); w.writeheader(); w.writerows(rows)
for r in rows:
    print(r)

# Fundamental gain trajectory during the 5 % staircase (block 512): per-step lock-in, last 50 ms.
y = np.load(work / 'steps_5pct.npy'); byp = render(renderer, inp / 'tc07_held.wav', work / 'byp_512.wav', chug=0)[0]
traj = []
for i in range(41):
    s = (1.0 + 0.1 * i) if i <= 20 else (3.2 + 0.1 * (i - 20))
    knob = 5 * i if i <= 20 else 100 - 5 * (i - 20)
    a, b = int((s + 0.05) * SR), int((s + 0.1) * SR) - 1
    for k in (1, 2):
        ph = np.exp(-2j * np.pi * 41.2034 * k * np.arange(a, b) / SR)
        g = np.sum(y[a:b] * ph) / np.sum(byp[a:b] * ph)
        traj.append(dict(step=i, knob=knob, harmonic=k, gain_db=round(db(abs(g)), 3),
                         phase_deg=round(float(np.degrees(np.angle(g))), 2)))
with open(out / 'held-staircase.csv', 'w', newline='') as fh:
    w = csv.DictWriter(fh, fieldnames=traj[0].keys()); w.writeheader(); w.writerows(traj)

# ---- 2. start right after reset vs settled mix -------------------------------------------
_, (di, *_) = read_wav(HERE.parent / 'thall-chug/inputs/tc02_di.wav')
clips = {'palm_mute': 288000, 'open_notes': 24000, 'fast_16ths': 912000}
rows = []
for name, s in clips.items():
    clip = di[s + 0: s + SR]  # starts with the section's lead-in, first hit inside
    lead = np.concatenate([np.zeros(SR), clip])
    write_wav(work / f'{name}_cold.wav', clip)
    write_wav(work / f'{name}_warm.wav', lead)
    for c in (25, 50, 100):
        cold = render(renderer, work / f'{name}_cold.wav', work / f'{name}_cold_{c}.wav', chug=c)[0]
        warm = render(renderer, work / f'{name}_warm.wav', work / f'{name}_warm_{c}.wav', chug=c)[0][SR:]
        bypass = render(renderer, work / f'{name}_cold.wav', work / f'{name}_byp.wav', chug=0)[0]
        for wa, wb in ((0, 0.02), (0.02, 0.1), (0.1, 0.3), (0.3, 1.0)):
            a, b = int(wa * SR), int(wb * SR)
            e = lambda v: 10 * np.log10(np.mean(v[a:b] ** 2) + 1e-20)
            rows.append(dict(clip=name, chug=c, window=f'{int(wa * 1000)}-{int(wb * 1000)}ms',
                             cold_vs_bypass_db=round(e(cold) - e(bypass), 3),
                             warm_vs_bypass_db=round(e(warm) - e(bypass), 3),
                             cold_minus_warm_db=round(e(cold) - e(warm), 3),
                             max_abs_diff=float(np.max(np.abs(cold[a:b] - warm[a:b])))))
with open(out / 'reset-vs-settled.csv', 'w', newline='') as fh:
    w = csv.DictWriter(fh, fieldnames=rows[0].keys()); w.writeheader(); w.writerows(rows)
for r in rows:
    print(r)
