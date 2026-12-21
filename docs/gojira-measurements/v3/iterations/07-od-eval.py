#!/usr/bin/env python3
"""07-od-tone eval. Usage (repo root): python3 -I 07-od-eval.py BIN WORK_DIR INPUT_WAV REF_TRAIN_DIR REF_HOLD_DIR [REF_VAL_DIR [REF_VAL2_DIR]] [--dump curves.json] [--set id=v ...]
OD Tone positions 0..1 step .125 at Drive 5 Level 5 (train 0/.25/.5/.75/1 = REF_TRAIN_DIR tone_17_*, hold-out .125/.375/.625/.875 = REF_HOLD_DIR),
plus Tone x Drive cross-check (REF_HOLD_DIR td_17_d{0,1}_t{0,.5,1}). Archive S4Drive FR (STFT 2048 Nuttall, 1/6 oct 65 Hz-8 kHz), offset removed.
Verdict per row: fr_rms <= 0.5 dB. Also prints the absolute level offset (calibration), which is judged separately."""
import importlib.util, json, math, statistics, subprocess, sys
from pathlib import Path
REG = Path('docs/archive/regression/regress.py').resolve()
args = sys.argv[1:]; sys.argv = [str(REG)]
spec = importlib.util.spec_from_file_location('regress', REG)
m = importlib.util.module_from_spec(spec); sys.modules['regress'] = m; spec.loader.exec_module(m)
A = m.A; LEAD = 72000
extra = []; dump = None
if '--set' in args:
    i = args.index('--set'); extra = args[i:]; args = args[:i]
if '--dump' in args:
    i = args.index('--dump'); dump = args[i + 1]; args = args[:i] + args[i + 2:]
binp, work, inp, rtrain, rhold = args[0], Path(args[1]), args[2], Path(args[3]), Path(args[4])
rval = Path(args[5]) if len(args) > 5 else None
rval2 = Path(args[6]) if len(args) > 6 else None   # optional: second independent set (1/32, 3/32, 29/32, 31/32), taken after the 1/16 knots were added   # optional: independent validation positions (tone_17_{t}) never used in a fit
work.mkdir(parents=True, exist_ok=True)

def fr(l):
    F, IN = m._s4_input(); rows = m._s4_split(m._s4_power(l), F); bins = {}
    for (f, ef, *_), ie in zip(rows, IN):
        if 65 <= f <= 8000 and ef > 0 and ie[1] > 0:
            bins.setdefault(round(6 * math.log2(f / 65)), []).append(10 * math.log10(ef / ie[1]))
    return {b: statistics.median(v) for b, v in bins.items()}

def cmp(a, b):
    d = [a[k] - b[k] for k in sorted(a) if k in b]; off = statistics.median(d)
    return off, math.sqrt(sum((x - off) ** 2 for x in d) / len(d)), max(abs(x - off) for x in d)

def render(drive, tone, out):
    cmd = [binp, '--in', inp, '--out', str(out), '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet',
           '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', f'odDrive={drive:g}', '--set', 'odLevel=5', '--set', f'odTone={tone:g}']
    for s in ('chug=0', 'stereoIn=0', 'tunerMute=0', 'revDark=0', 'ampUseNam=1', 'ampNormNam=1'): cmd += ['--set', s]
    subprocess.run(cmd + extra, check=True, stdout=subprocess.DEVNULL)

cases = []
for t in (0, .125, .25, .375, .5, .625, .75, .875, 1):
    cases.append((f'tone{t:g}', 'train' if t in (0, .25, .5, .75, 1) else 'hold', 5, t,
                  (rtrain if t in (0, .25, .5, .75, 1) else rhold) / f'tone_17_{t:g}_S4_-18_r1.wav'))
for dv in (0, 1):
    for t in (0, .5, 1):
        cases.append((f'd{10 * dv:g}t{t:g}', 'cross', 10 * dv, t, rhold / f'td_17_d{dv:g}_t{t:g}_S4_-18_r1.wav'))
if rval:
    for t in (0.0625, 0.1875, 0.3125, 0.6875, 0.8125, 0.9375):
        cases.append((f'tone{t:g}', 'val', 5, t, rval / f'tone_17_{t:g}_S4_-18_r1.wav'))
if rval2:
    for t in (0.03125, 0.09375, 0.90625, 0.96875):
        cases.append((f'tone{t:g}', 'val2', 5, t, rval2 / f'tone_17_{t:g}_S4_-18_r1.wav'))
n = npass = 0; curves = {}
for name, kind, drive, t, ref in cases:
    if not ref.exists(): print(name, kind, 'NO REF'); continue
    out = work / f'od_{name}.wav'; render(drive, 10 * t, out)
    co, cr = fr(A.decode(out)[0]), fr(A.decode(ref)[0][LEAD:])
    o, rms, mx = cmp(co, cr); v = 'PASS' if rms <= 0.5 else 'FAIL'; n += 1; npass += v == 'PASS'
    curves[name] = {'ours': co, 'ref': cr}
    print(f'{name}\t{kind}\tdrive {drive:g}\toff {o:+.2f}\trms {rms:.2f}\tmax {mx:.2f}\t{v}')
print(f'PASS {npass}/{n}')
if dump: Path(dump).write_text(json.dumps(curves))
