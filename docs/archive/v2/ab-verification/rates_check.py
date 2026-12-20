#!/usr/bin/env python3
"""SPEC-V2 §7 «Частоты»: BuzzRig на 44.1 / 48 / 96 кГц через build/buzzrig_render (--sr-check --alloc-check).

Сигналы генерируются на каждой частоте отдельно (одинаковые по времени и частоте), метрики — в мс / Гц / центах,
чтобы проверить инвариантность к частоте дискретизации. Требует numpy, scipy, soundfile (venv вне проекта).

  python rates_check.py [--out DIR] [--jobs N]
Выход: rates-metrics.csv (кейс × частота × метрика), rates-runs.tsv (команды, PDC, аллокации, sr_check).
"""
from __future__ import annotations
import argparse, csv, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import numpy as np
import soundfile as sf
from scipy.optimize import minimize_scalar
from scipy.signal import welch, csd, hilbert

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
BIN = ROOT / 'build/buzzrig_render'
RATES = (44100, 48000, 96000)
S2_HZ = (41.2, 55, 61.74, 73.42, 82.41, 110, 147, 220, 440, 880, 1760, 3520)
TONE_S, GAP_S, LEAD_S = 2.5, 0.5, 1.0


# ------------------------------------------------------------------ signals (same timing at every rate)
def s2(sr):
    parts = [np.zeros(int(LEAD_S * sr))]
    amp = 10 ** (-18 / 20) * np.sqrt(2)
    for f in S2_HZ:
        t = np.arange(int(TONE_S * sr)) / sr
        x = amp * np.sin(2 * np.pi * f * t)
        r = int(0.01 * sr); x[:r] *= np.linspace(0, 1, r); x[-r:] *= np.linspace(1, 0, r)
        parts += [x, np.zeros(int(GAP_S * sr))]
    return np.concatenate(parts + [np.zeros(sr)])


def impulse(sr, length=8.0, at=0.5):
    x = np.zeros(int(length * sr)); x[int(at * sr)] = 0.5
    return x


def sine(sr, f=220, db=-12, length=4.0):
    t = np.arange(int(length * sr)) / sr
    return 10 ** (db / 20) * np.sqrt(2) * np.sin(2 * np.pi * f * t)


def burst(sr, f=1000, ms=50, length=4.0, at=0.5):
    """Hann-windowed 1 kHz burst, −12 dBFS peak: band-limited, so repeat energy does not depend on the sample rate."""
    n = int(ms / 1000 * sr); t = np.arange(n) / sr
    x = np.zeros(int(length * sr)); x[int(at * sr):int(at * sr) + n] = 0.25 * np.hanning(n) * np.sin(2 * np.pi * f * t)
    return x


def gate_sig(sr):
    """220 Гц: 1 с тишины, 1,5 с −40 dBFS, 1,5 с −80 dBFS, 1,5 с −40 dBFS."""
    t = np.arange(int(1.5 * sr)) / sr
    tone = lambda db: 10 ** (db / 20) * np.sqrt(2) * np.sin(2 * np.pi * 220 * t)
    return np.concatenate([np.zeros(sr), tone(-40), tone(-80), tone(-40), np.zeros(sr // 2)])


def noise(sr, length=10.0, db=-24):
    rng = np.random.default_rng(1234)
    return 10 ** (db / 20) * rng.standard_normal(int(length * sr))


SIGNALS = {'s2': s2, 'impulse': impulse, 'sine220': sine, 'sine1k': lambda sr: sine(sr, 1000, -18, 12.0),
           'gate': gate_sig, 'burst': burst, 'noise': noise}

# ------------------------------------------------------------------ cases: (name, signal, --set list, extra args, metric fn)
CASES = [
    ('baseline', 'impulse', [], []),
    ('transpose_-12', 's2', ['transpose=-12'], []),
    ('transpose_-05', 's2', ['transpose=-5'], []),
    ('transpose_+07', 's2', ['transpose=7'], []),
    ('transpose_-05_hq', 'impulse', ['transpose=-5', 'pitchHq=1'], []),
    ('gate_-60', 'gate', ['gateThresh=-60'], []),
    ('doubler_6ms', 'impulse', ['doublerOn=1', 'doublerSpread=6'], []),
    ('od_mid', 'sine220', ['preFxSecOn=1', 'odOn=1', 'odDrive=5', 'odTone=5', 'odLevel=5'], []),
    ('drt_mid', 'sine220', ['preFxSecOn=1', 'drtOn=1', 'drtDist=4', 'drtFilter=5', 'drtLevel=5'], []),
    ('phaser_mid', 'sine1k', ['preFxSecOn=1', 'phsrOn=1', 'phsrRate=0.65', 'phsrDepth=6', 'phsrFb=4.5', 'phsrMix=5'], []),
    ('chorus_mid', 'sine1k', ['preFxSecOn=1', 'chrOn=1', 'chrRate=0.85', 'chrDepth=5.5', 'chrFb=2', 'chrMix=4.5'], []),
    ('eq_1k_+6', 'noise', ['eqSecOn=1', 'eq1k=6', 'eqHpf=65', 'eqLpf=14500'], []),
    ('delay_free_400', 'burst', ['postFxSecOn=1', 'dlyOn=1', 'dlySync=0', 'dlyTime=400', 'dlyFb=40', 'dlyMix=30', 'dlyPingPong=0'], []),
    ('delay_host_1-8D', 'burst', ['postFxSecOn=1', 'dlyOn=1', 'dlySync=1', 'dlyNote=4', 'dlyFb=40', 'dlyMix=30', 'dlyPingPong=0'], ['--bpm', '120']),
    ('reverb_mid', 'impulse', ['postFxSecOn=1', 'revOn=1', 'revDecay=5.5', 'revMix=100', 'revShimmer=0'], []),
    ('shimmer_60', 'impulse', ['postFxSecOn=1', 'revOn=1', 'revDecay=6', 'revMix=100', 'revShimmer=60'], []),
]


def render(case, sr, inp, out):
    name, sig, sets, extra = case
    cmd = [str(BIN), '--in', str(inp), '--out', str(out), '--all-off', '--tail-sec', '0', '--sr-check', '--alloc-check',
           '--print-latency'] + extra
    for s in sets:
        cmd += ['--set', s]
    p = subprocess.run(cmd, capture_output=True, text=True)
    log = p.stdout + p.stderr
    g = lambda k: (re.search(rf'{k}\s+(\S+)', log) or [None, ''])[1]
    return {'case': name, 'sr': sr, 'rc': p.returncode, 'latency_samples': g('latency_samples'), 'latency_ms': g('latency_ms'),
            'alloc_new_calls': g('alloc_check_new_calls'), 'alloc_blocks': g('alloc_check_blocks_total'),
            'sr_check_out': 'OK' if 'output OK sr=%d' % sr in log else 'FAIL', 'cmd': ' '.join(cmd)}


# ------------------------------------------------------------------ metrics
def freq_refine(x, sr, f0):
    w = np.hanning(len(x)); xw = x * w; t = np.arange(len(x)) / sr
    mag = lambda f: -abs(np.dot(xw, np.exp(-2j * np.pi * f * t)))
    grid = f0 * 2 ** (np.linspace(-60, 60, 241) / 1200)          # coarse 0.5-cent grid first (avoid side lobes)
    g = grid[int(np.argmin([mag(f) for f in grid]))]
    r = minimize_scalar(mag, bounds=(g * 2 ** (-0.6 / 1200), g * 2 ** (0.6 / 1200)), method='bounded', options={'xatol': 1e-7})
    return r.x


def db(x):
    return 20 * np.log10(max(float(np.sqrt(np.mean(np.square(x)))), 1e-12))


def m_transpose(x, y, sr, st):
    out = []
    for i, f in enumerate(S2_HZ):
        a = int((LEAD_S + i * (TONE_S + GAP_S) + 0.5) * sr); b = a + int(1.5 * sr)
        tgt = f * 2 ** (st / 12)
        fy = freq_refine(y[a:b], sr, tgt)
        out.append((1200 * np.log2(fy / tgt), db(y[a:b]) - db(x[a:b])))
    c = np.array([o[0] for o in out]); l = np.array([o[1] for o in out])
    return {'cents_med_abs': np.median(abs(c)), 'cents_max_abs': np.max(abs(c)), 'level_med_db': np.median(l),
            'level_max_abs_db': np.max(abs(l))}


def first_peak_ms(y, sr, start_s, after_ms=0.0, thr=0.5):
    a = int((start_s + after_ms / 1000) * sr)
    seg = np.abs(y[a:]); i = np.argmax(seg > thr * seg.max())
    return (a + i) / sr * 1000


def m_impulse_latency(x, y, sr):
    """sample-accurate output peak relative to the input impulse (ms)."""
    i0 = np.argmax(np.abs(x)); i1 = np.argmax(np.abs(y))
    return {'peak_delay_ms': (i1 - i0) / sr * 1000, 'gain_db': 20 * np.log10(abs(y[i1]) / abs(x[i0]))}


def m_doubler(x, yl, yr, sr):
    i0 = np.argmax(np.abs(x))
    l = np.argmax(np.abs(yl)); r = np.argmax(np.abs(yr))
    return {'L_delay_ms': (l - i0) / sr * 1000, 'R_minus_L_ms': (r - l) / sr * 1000, 'L_gain_db': 20 * np.log10(abs(yl[l]) / abs(x[i0]))}


def m_gate(x, y, sr):
    env = lambda s: np.sqrt(np.convolve(s ** 2, np.ones(int(0.005 * sr)) / int(0.005 * sr), 'same'))
    ex, ey = env(x), env(y)
    seg = lambda t0, t1: slice(int(t0 * sr), int(t1 * sr))
    open_db = db(y[seg(1.5, 2.4)]) - db(x[seg(1.5, 2.4)])
    closed_db = db(y[seg(3.0, 3.9)]) - db(x[seg(3.0, 3.9)])
    t_step = 2.5; ref = db(y[seg(2.3, 2.45)])
    k = int(t_step * sr); after = 20 * np.log10(np.maximum(ey[k:k + int(1.4 * sr)], 1e-12)) - ref
    # time to fall 60 dB below open level (input itself falls 40 dB)
    close_ms = (np.argmax(after < -60) / sr * 1000) if np.any(after < -60) else float('nan')
    k2 = int(4.0 * sr); after2 = 20 * np.log10(np.maximum(ey[k2:k2 + int(0.5 * sr)], 1e-12)) - ref
    open_ms = (np.argmax(after2 > -3) / sr * 1000) if np.any(after2 > -3) else float('nan')
    return {'open_gain_db': open_db, 'closed_atten_db': closed_db, 'close_to_-60_ms': close_ms, 'reopen_to_-3_ms': open_ms}


def harmonics(y, sr, f0=220.0):
    seg = y[int(1.0 * sr):int(3.0 * sr)]
    w = np.hanning(len(seg)); t = np.arange(len(seg)) / sr
    amp = lambda f: 2 * abs(np.dot(seg * w, np.exp(-2j * np.pi * f * t))) / w.sum()
    a = [amp(f0 * k) for k in range(1, 6)]
    thd = np.sqrt(sum(v * v for v in a[1:])) / a[0]
    return {'out_rms_dbfs': db(seg), 'thd_pct': 100 * thd, **{f'H{k}_dBc': 20 * np.log10(a[k - 1] / a[0] + 1e-15) for k in range(2, 6)}}


def mod_rate(y, sr):
    """dominant envelope modulation frequency 0.1–4 Hz (Hilbert envelope, 1 Hz-ish -> long FFT)."""
    e = np.abs(hilbert(y[int(1 * sr):]))
    d = max(1, sr // 1000); e = e[::d]; fs = sr / d
    e = e - e.mean(); n = 1 << 22
    sp = np.abs(np.fft.rfft(e * np.hanning(len(e)), n)); fr = np.fft.rfftfreq(n, 1 / fs)
    m = (fr > 0.1) & (fr < 4); k = np.argmax(np.where(m, sp, 0))
    depth = 20 * np.log10(np.percentile(np.abs(hilbert(y[int(1 * sr):])), 95) / np.percentile(np.abs(hilbert(y[int(1 * sr):])), 5))
    return {'env_mod_hz': fr[k], 'env_range_db': depth}


def m_eq(x, y, sr):
    f, pxy = csd(x, y, sr, nperseg=sr // 2); _, pxx = welch(x, sr, nperseg=sr // 2)
    h = 20 * np.log10(np.abs(pxy / pxx) + 1e-12)
    pick = lambda hz: float(np.interp(hz, f, h))
    band = (f > 300) & (f < 3000); fpk = f[band][np.argmax(h[band])]
    ref = pick(400) if False else np.median(h[(f > 3000) & (f < 6000)])
    lo = f[(f > 20) & (f < 300)][np.argmax(h[(f > 20) & (f < 300)] > ref - 3)]
    hi_mask = (f > 6000) & (f < sr / 2 * 0.95); hi = f[hi_mask][np.argmax(h[hi_mask] < ref - 3)] if np.any(h[hi_mask] < ref - 3) else float('nan')
    return {'peak_hz': fpk, 'gain_1k_db': pick(1000) - ref, 'hpf_-3db_hz': lo, 'lpf_-3db_hz': hi}


def m_delay(x, y, sr):
    i0 = np.argmax(np.abs(x)); dry = np.argmax(np.abs(y[:i0 + int(0.03 * sr)]))
    a = dry + int(0.05 * sr); r1 = a + np.argmax(np.abs(y[a:a + int(1.5 * sr)]))
    b = r1 + int(0.05 * sr); r2 = b + np.argmax(np.abs(y[b:b + int(1.5 * sr)]))
    return {'first_repeat_ms': (r1 - dry) / sr * 1000, 'second_repeat_ms': (r2 - r1) / sr * 1000,
            'repeat1_db': en(y, r1, sr) - en(y, dry, sr), 'fb_ratio_db': en(y, r2, sr) - en(y, r1, sr)}


def en(y, i, sr, half_ms=40):
    """energy (dB) of ±40 ms around a repeat: peak amplitude of a low-passed click depends on the sample rate."""
    h = int(half_ms / 1000 * sr)
    return 10 * np.log10(np.sum(y[max(0, i - h):i + h] ** 2) + 1e-30)


def m_reverb(x, yl, yr, sr):
    y = np.sqrt(0.5 * (yl ** 2 + yr ** 2)); i0 = np.argmax(np.abs(x))
    e = y ** 2; pk = e.max()
    on = np.argmax(e > pk * 10 ** (-40 / 10))
    sch = np.cumsum(e[::-1])[::-1]; sch_db = 10 * np.log10(sch / sch[0] + 1e-30)
    t5 = np.argmax(sch_db < -5); t25 = np.argmax(sch_db < -25)
    rt60 = (t25 - t5) / sr * 3 if t25 > t5 else float('nan')
    w = int(0.1 * sr); en = [10 * np.log10(np.sum(e[on + k * w:on + (k + 1) * w]) + 1e-30) for k in range(6)]
    return {'onset_ms': (on - i0) / sr * 1000, 'rt60_s_T20': rt60, 'energy_100-200ms_rel_db': en[1] - en[0],
            'energy_500-600ms_rel_db': en[5] - en[0]}


def analyse(case, sr, xin, out):
    y, _ = sf.read(out, always_2d=True); yl, yr = y[:, 0], y[:, 1]; x = xin
    name = case[0]
    if name.startswith('transpose') and not name.endswith('hq'):
        return m_transpose(x, yl, sr, int(name.split('_')[1]))
    if name in ('baseline', 'transpose_-05_hq'):
        return m_impulse_latency(x, yl, sr)
    if name == 'gate_-60':
        return m_gate(x, yl, sr)
    if name == 'doubler_6ms':
        return m_doubler(x, yl, yr, sr)
    if name in ('od_mid', 'drt_mid'):
        return harmonics(yl, sr)
    if name in ('phaser_mid', 'chorus_mid'):
        return {**{k + '_L': v for k, v in mod_rate(yl, sr).items()}, **{k + '_R': v for k, v in mod_rate(yr, sr).items()}}
    if name == 'eq_1k_+6':
        return m_eq(x, yl, sr)
    if name.startswith('delay'):
        return m_delay(x, yl, sr)
    if name in ('reverb_mid', 'shimmer_60'):
        return m_reverb(x, yl, yr, sr)
    return {}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', default=str(HERE / 'rates'))
    ap.add_argument('--jobs', type=int, default=6)
    a = ap.parse_args()
    out = Path(a.out); (out / 'in').mkdir(parents=True, exist_ok=True); (out / 'out').mkdir(exist_ok=True)
    inputs = {}
    for sr in RATES:
        for k, fn in SIGNALS.items():
            x = fn(sr); p = out / 'in' / f'{k}_{sr}.wav'
            sf.write(p, np.stack([x, x], 1).astype(np.float32), sr, subtype='FLOAT')
            inputs[(k, sr)] = (x, p)
    jobs = [(c, sr) for c in CASES for sr in RATES]

    def one(job):
        c, sr = job
        x, p = inputs[(c[1], sr)]
        o = out / 'out' / f'{c[0]}_{sr}.wav'
        run = render(c, sr, p, o)
        met = analyse(c, sr, x, o) if run['rc'] == 0 else {}
        return run, met

    with ThreadPoolExecutor(a.jobs) as ex:
        res = list(ex.map(one, jobs))
    with open(out / 'rates-runs.tsv', 'w', newline='') as f:
        w = csv.DictWriter(f, list(res[0][0].keys()), delimiter='\t'); w.writeheader(); [w.writerow(r) for r, _ in res]
    rows = []
    for (run, met) in res:
        for k, v in met.items():
            rows.append({'case': run['case'], 'sr': run['sr'], 'metric': k, 'value': f'{float(v):.4f}'})
    with open(out / 'rates-metrics.csv', 'w', newline='') as f:
        w = csv.DictWriter(f, ['case', 'sr', 'metric', 'value']); w.writeheader(); w.writerows(rows)
    # pivot to stdout
    piv = {}
    for r in rows:
        piv.setdefault((r['case'], r['metric']), {})[r['sr']] = float(r['value'])
    print('case\tmetric\t44100\t48000\t96000\tmax|Δ| vs 48k')
    for (c, m), d in piv.items():
        ref = d.get(48000, float('nan'))
        dev = max(abs(d.get(s, float('nan')) - ref) for s in (44100, 96000))
        print(f'{c}\t{m}\t' + '\t'.join(f'{d.get(s, float("nan")):.3f}' for s in RATES) + f'\t{dev:.3f}')
    bad = [r for r, _ in res if r['rc'] != 0 or r['sr_check_out'] != 'OK' or r['alloc_new_calls'] not in ('0',)]
    print(f'\nruns={len(res)} failures/allocs={len(bad)}', *[f"{b['case']}@{b['sr']} rc={b['rc']} sr={b['sr_check_out']} new={b['alloc_new_calls']}" for b in bad], sep='\n')


if __name__ == '__main__':
    main()
