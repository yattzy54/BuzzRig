#!/usr/bin/env python3
"""04-sub-c G3 v2: absolute tail level of the sub voice after note end. Thresholds are in 04-sub-c-g3-definition.md
(committed before this script existed). This script only implements that definition.

Usage: python3 04-sub-c-g3.py RENDER_BIN RUN_DIR ARCHIVE_DIR DEF_COMMIT > 04-sub-c-g3-results.txt
  ARCHIVE_DIR = directory that contains thall-chug-tc05/inputs and v2/ab-verification/work/in (docs/archive of the main tree)
  DEF_COMMIT  = commit with the definition; its SHA-256 must equal the working-tree file's.
"""
import hashlib
import subprocess
import sys
from pathlib import Path

import numpy as np
from scipy.io import wavfile

render, run, archive, defc = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3]), sys.argv[4]
run.mkdir(parents=True, exist_ok=True)
here = Path(__file__).resolve().parent
dpath = here / '04-sub-c-g3-definition.md'
h_work = hashlib.sha256(dpath.read_bytes()).hexdigest()
h_commit = hashlib.sha256(subprocess.run(
    ['git', 'show', f'{defc}:docs/gojira-measurements/v3/iterations/04-sub-c-g3-definition.md'],
    check=True, capture_output=True, cwd=here).stdout).hexdigest()
print(f'definition SHA-256 working tree {h_work}\ndefinition SHA-256 in {defc}  {h_commit}\nidentical: {h_work == h_commit}')
assert h_work == h_commit, 'definition changed after the commit'

SR, LAT = 48000, 116
REL_MIN, ABS_MAX, FRAC, MIN_NOTES = 40.0, -60.0, 0.9, 3
MIXES = (50, 70, 100)
tc = archive / 'thall-chug-tc05/inputs'
di = archive / 'v2/ab-verification/work/in'
inputs = {'tc05_low': tc / 'tc05_chug_in.wav', 'DI_A01': di / 'DI_A01.wav', 'DI_B01': di / 'DI_B01.wav',
          'DI_A04': di / 'DI_A04.wav', 'DI_A02': di / 'DI_A02.wav', 'DI_A03': di / 'DI_A03.wav',
          'DI_A06': di / 'DI_A06.wav', 'DI_B02': di / 'DI_B02.wav'}


def read(path):
    sr, x = wavfile.read(path)
    assert sr == SR, (path, sr)
    if np.issubdtype(x.dtype, np.integer):
        x = x.astype(np.float64) / (2 ** (x.dtype.itemsize * 8 - 1))
    x = x.astype(np.float64)
    return x if x.ndim == 1 else x[:, 0]


def db(v):
    return 20 * np.log10(max(v, 1e-12))


def rms(x):
    return float(np.sqrt(np.mean(x * x))) if len(x) else 0.0


def synth(kind):
    rng = np.random.default_rng(20260101)
    shift = 0.5 if kind == 'lowB' else 1.0
    longf = [82.41, 61.74, 55.0, 82.41, 61.74, 55.0]
    shortf = [82.41, 61.74] * 4
    if kind == 'lowB':
        longf = [30.87, 41.20, 27.5, 30.87, 41.20, 27.5]
        shortf = [41.20, 30.87] * 4
    n = int(SR * (1.0 + 6 * 3.2 + 8 * 1.0 + 1.0))
    x = np.zeros(n)
    t0 = 1.0
    plan = [(f, 0.6, 3.2) for f in longf] + [(f, 0.06, 1.0) for f in shortf]
    for f, tau, step in plan:
        m = int(SR * min(step, 3.0))
        t = np.arange(m) / SR
        v = sum(np.sin(2 * np.pi * f * k * t) / k for k in range(1, 7)) * np.exp(-t / tau)
        v *= 10 ** (-12 / 20) / np.abs(v).max()
        v[:int(0.002 * SR)] *= np.linspace(0, 1, int(0.002 * SR))
        i = int(t0 * SR)
        x[i:i + m] += v
        t0 += step
    if kind == 'noisy':
        t = np.arange(n) / SR
        hum = np.sin(2 * np.pi * 50 * t) + 0.5 * np.sin(2 * np.pi * 100 * t)
        hum *= 10 ** (-66 / 20) / rms(hum)
        noise = rng.standard_normal(n)
        noise *= 10 ** (-75 / 20) / rms(noise)
        x += hum + noise
    return x


def write_syn(name, kind):
    p = run / f'{name}_in.wav'
    wavfile.write(p, SR, synth(kind).astype(np.float32))
    return p


def smooth_env(x, ms):
    n = max(1, int(SR * ms / 1000))
    return np.sqrt(np.convolve(x * x, np.ones(n) / n, mode='same'))


def detect(x):
    """Onsets (e5 rise) and note ends (definition items 2-3). Returns list of (onset, end, next_onset or None)."""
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
    notes = []
    for k, o in enumerate(ons):
        end = ons[k + 1] if k + 1 < len(ons) else len(x) - int(0.4 * SR)
        seg = e20[o:end]
        if len(seg) < int(0.5 * SR):
            continue
        pk = seg[: int(0.1 * SR)].max()
        below = np.where(seg[int(0.1 * SR):] < pk * 10 ** (-30 / 20))[0]
        if len(below):
            notes.append((o, o + int(0.1 * SR) + below[0], ons[k + 1] if k + 1 < len(ons) else None))
    return ons, notes


def do_render(name, src, m):
    dest = run / f'{name}_s{m}.wav'
    if not dest.exists():
        cmd = [str(render), '--in', str(src), '--out', str(dest), '--all-off', '--block', '512', '--quiet',
               '--set', 'chugAdv_engine=1', '--set', 'chugAdv_chug=50', '--set', 'chugAdv_low_cut=85',
               '--set', 'chugAdv_focus_freq=145', '--set', 'chugAdv_mode=Tight', '--set', f'chugAdv_sub_mix={m}']
        subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return read(dest)


def band_in(x, a, b, lo=30, hi=130):
    seg = x[a:b]
    if len(seg) < 64:
        return float('nan')
    sp = np.fft.rfft(seg * np.hanning(len(seg)))
    f = np.fft.rfftfreq(len(seg), 1 / SR)
    msk = (f >= lo) & (f <= hi)
    # Parseval with Hann power compensation
    pw = np.sum(np.abs(sp[msk]) ** 2) * 2 / (np.sum(np.hanning(len(seg)) ** 2) * len(seg))
    return 10 * np.log10(max(pw, 1e-24))


all_inputs = dict(inputs)
for nm, kd in (('syn_clean', 'clean'), ('syn_noisy', 'noisy'), ('syn_lowB', 'lowB')):
    all_inputs[nm] = write_syn(nm, kd)

print(f'\nG3 v2 thresholds: R >= {REL_MIN} dB and L_tail <= {ABS_MAX} dBFS per note; >= {FRAC:.0%} of notes pass, median L_tail <= {ABS_MAX}, median R >= {REL_MIN}; < {MIN_NOTES} notes = INSUFFICIENT')
summary = {}
for name, src in all_inputs.items():
    x = read(src)
    ons, notes = detect(x)
    ys = {m: do_render(name, src, m) for m in (0,) + MIXES}
    n = min(len(v) for v in ys.values())
    ys = {k: v[:n] for k, v in ys.items()}
    print(f'\n== {name}: {len(x) / SR:.1f} s, onsets {len(ons)}, notes with detected end {len(notes)}')
    usable = []
    for (o, e, nxt) in notes:
        a, b = e + LAT + int(0.1 * SR), e + LAT + int(0.3 * SR)
        if b >= n:
            continue
        if nxt is not None and nxt + LAT < b + int(0.02 * SR):
            continue
        usable.append((o, e, a, b))
    print(f'  usable notes (window free of next onset, inside file): {len(usable)}')
    verdicts = {}
    for m in MIXES:
        L, R, ok, main_l, in_l = [], [], [], [], []
        detail = []
        for (o, e, a, b) in usable:
            s = ys[m] - ys[0]
            lt = db(rms(s[a:b]))
            pn = db(np.abs(ys[m][o + LAT: e + LAT + 1]).max())
            L.append(lt)
            R.append(pn - lt)
            ok.append((pn - lt >= REL_MIN) and (lt <= ABS_MAX))
            main_l.append(db(rms(ys[0][a:b])))
            in_l.append(band_in(x, e + int(0.1 * SR), e + int(0.3 * SR)))
            detail.append(f'      note onset {o / SR:7.2f} s, length {(e - o) / SR:5.2f} s: peak {pn:7.2f} dBFS, L_tail {lt:7.2f} dBFS, R {pn - lt:6.1f} dB, '
                          f'{"ok" if ok[-1] else "NOT ok"}')
        if len(usable) < MIN_NOTES:
            v = 'INSUFFICIENT'
        else:
            good = np.mean(ok) >= FRAC and np.median(L) <= ABS_MAX and np.median(R) >= REL_MIN
            v = 'PASS' if good else 'FAIL'
        verdicts[m] = v
        if usable:
            print(f'  Sub {m:3d}%: L_tail median {np.median(L):7.2f} dBFS (max {max(L):7.2f}) | R median {np.median(R):6.1f} dB '
                  f'(p5 {np.percentile(R, 5):6.1f}, worst {min(R):6.1f}) | notes passing {sum(ok)}/{len(ok)} | '
                  f'info: main branch median {np.median(main_l):7.2f} dBFS, input 30-130 Hz median {np.nanmedian(in_l):7.2f} dB  -> {v}')
            if m == 100 and not all(ok):
                print('    per-note detail (Sub 100 %, input has failing notes; informational):')
                print('\n'.join(detail))
        else:
            print(f'  Sub {m:3d}%: no usable notes -> {v}')
    summary[name] = verdicts
print('\nSummary (G3 v2)')
for name, v in summary.items():
    vs = list(v.values())
    tot = 'FAIL' if 'FAIL' in vs else ('INSUFFICIENT' if 'INSUFFICIENT' in vs else 'PASS')
    print(f'  {name:10s} Sub50 {v[50]:12s} Sub70 {v[70]:12s} Sub100 {v[100]:12s} -> {tot}')
