#!/usr/bin/env python3
"""07-drt-lf eval. Usage (repo root): python3 -I 07-lf-eval.py BIN WORK_DIR [s4] [s3] [--set id=v ...]
DRT (pedal_21) against the archived Gojira X captures (docs/archive/v2/.../raw/reference), archive methods unchanged:
  S4_-18 (Filter 5, Level 5): Dist 0/5/10 -> fr_rms, fr_offset (S4Drive: STFT 2048 Nuttall, 1/6 oct 65 Hz..8 kHz, offset removed),
  level_delta (RMS of file L, ours - ref)
  S3 tone segments, all pedal_21 S3 cases: ours - ref segment RMS at 55/82/110/220 Hz and the H2 control
  (max H2 over S3 220/1000 Hz segments with output fundamental > -90 dBFS, criterion <= -90 dBc, archive `DRT even_h2_max_dbc`)."""
import importlib.util, math, statistics, subprocess, sys, csv
from pathlib import Path
REG = Path('docs/archive/regression/regress.py').resolve()
args = sys.argv[1:]; sys.argv = [str(REG)]
spec = importlib.util.spec_from_file_location('regress', REG)
m = importlib.util.module_from_spec(spec); sys.modules['regress'] = m; spec.loader.exec_module(m)
A = m.A
extra = []
if '--set' in args:
    i = args.index('--set'); extra = args[i:]; args = args[:i]
binp, work = args[0], Path(args[1]); work.mkdir(parents=True, exist_ok=True)
REF = Path('docs/archive/v2/runs/2026-12-19-v2/raw/reference')
SYN = Path('docs/archive/v2/inputs/synthetic')
only = args[2:]


def fin(name):
    return m.to_float_wav(SYN / name, work / f'in-{name}')


def render(inp, out, dist, level, filt):
    cmd = [binp, '--in', str(inp), '--out', str(out), '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet',
           '--set', 'preFxSecOn=1', '--set', 'drtOn=1', '--set', f'drtDist={10 * dist:g}', '--set', f'drtLevel={10 * level:g}',
           '--set', f'drtFilter={10 * filt:g}']
    for s in ('chug=0', 'stereoIn=0', 'tunerMute=0', 'revDark=0', 'ampUseNam=1', 'ampNormNam=1'):
        cmd += ['--set', s]
    subprocess.run(cmd + extra, check=True, stdout=subprocess.DEVNULL)


def fr(l):
    F, IN = m._s4_input(); rows = m._s4_split(m._s4_power(l), F); bins = {}
    for (f, ef, *_), ie in zip(rows, IN):
        if 65 <= f <= 8000 and ef > 0 and ie[1] > 0:
            bins.setdefault(round(6 * math.log2(f / 65)), []).append(10 * math.log10(ef / ie[1]))
    return {b: statistics.median(v) for b, v in bins.items()}


if not only or 's4' in only:
    print('# S4_-18, Filter 5, Level 5')
    s4 = fin('S4_-18.wav')
    for d in (0, 0.5, 1):
        out = work / f's4_{d:g}.wav'; render(s4, out, d, 0.5, 0.5)
        o = A.decode(out)[0]; r = A.decode(REF / f'pedal_21_{d:g}_S4_-18.wav')[0]
        a, b = fr(o), fr(r); ks = [k for k in sorted(a) if k in b]
        dv = [a[k] - b[k] for k in ks]; off = statistics.median(dv)
        rms = math.sqrt(sum((x - off) ** 2 for x in dv) / len(dv)); mx = max(abs(x - off) for x in dv)
        lv = A.db(A.rms(o)) - A.db(A.rms(r))
        res = ' '.join(f'{65 * 2 ** (k / 6):.0f}:{dv[i] - off:+.2f}' for i, k in enumerate(ks) if i % 2 == 0 and 65 * 2 ** (k / 6) < 600)
        ok = rms <= 0.5 and abs(lv) <= 1
        print(f'Dist {10 * d:g}\tfr_rms {rms:.3f}\toffset {off:+.2f}\tmax {mx:.2f}\tlevel_delta {lv:+.2f}\t{"PASS" if ok else "FAIL"}\t| {res}')

if not only or 's3' in only:
    print('# S3 (Level 5 unless level case, Filter per case): segment RMS ours - ref, dB, by input level dBFS')
    s3 = fin('S3.wav')
    plan = [r for r in csv.reader(open('docs/archive/v2/runs/2026-12-19-v2/plan.csv'))]
    h2all = []; tab = {}
    for r in plan:
        n = r[0]
        if not n.startswith('pedal_21_') or not r[2].endswith('S3.wav') or n.endswith('_repeat'):
            continue
        p = dict(kv.split('=') for kv in r[7].split(';'))
        dist, lev, flt = float(p['22']), float(p['23']), float(p['24'])
        out = work / f'{n}.wav'; render(s3, out, dist, lev, flt)
        o = A.decode(out)[0]; ref = A.decode(REF / f'{n}.wav')[0]
        so, sr = m._cov_s3(o), m._cov_s3(ref)
        for (hz, lv), s in so.items():
            if hz in (220.0, 1000.0) and 'h2' in s and s['fund'] > -90:
                h2all.append((s['h2'], n, hz, lv))
            if lev > 0 and (hz, lv) in sr and sr[(hz, lv)]['fund'] > -90 and s['fund'] > -90:
                tab.setdefault((n, hz), []).append((lv, s['rms'] - sr[(hz, lv)]['rms']))
    for n in ('pedal_21_0_0', 'pedal_21_0_0.5', 'pedal_21_0_1', 'pedal_21_0.25_level_0.5', 'pedal_21_0.5_0.5',
              'pedal_21_0.75_level_0.5', 'pedal_21_1_0.5'):
        for hz in (55.0, 82.0, 110.0, 220.0):
            if (n, hz) in tab:
                print(f'{n}\t{hz:g} Hz\t' + ' '.join(f'{lv}:{d:+.1f}' for lv, d in sorted(tab[(n, hz)])))
    h = max(h2all) if h2all else None
    print(f'H2 max over {len(h2all)} segments: {h[0]:.1f} dBc ({h[1]} {h[2]:g} Hz {h[3]} dBFS)\t{"PASS" if h and h[0] <= -90 else "FAIL"}')
    print('H2 worst 5:', ', '.join(f'{x[0]:.1f}@{x[1]}/{x[2]:g}/{x[3]}' for x in sorted(h2all, reverse=True)[:5]))
