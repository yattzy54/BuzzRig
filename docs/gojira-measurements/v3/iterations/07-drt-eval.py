#!/usr/bin/env python3
"""07-drt-filter eval. Usage (repo root): python3 -I 07-drt-eval.py BIN WORK_DIR INPUT_WAV REF_TRAIN_DIR REF_HOLD_DIR [--set id=v ...]
For each DRT Filter position (0..1 step .125; train .0/.25/.5/.75/1 = REF_TRAIN_DIR, hold-out .125/.375/.625/.875 = REF_HOLD_DIR)
renders BIN at Dist 5 Level 5 Filter 10*t and prints fr_rms/offset/max (archive S4Drive FR, offset removed) against the Gojira X capture,
plus the absolute level offset. Verdict per row: fr_rms <= 0.5 dB."""
import importlib.util, math, statistics, subprocess, sys
from pathlib import Path
REG = Path('docs/archive/regression/regress.py').resolve()
args = sys.argv[1:]; sys.argv = [str(REG)]
spec = importlib.util.spec_from_file_location('regress', REG)
m = importlib.util.module_from_spec(spec); sys.modules['regress'] = m; spec.loader.exec_module(m)
A = m.A; LEAD = 72000
extra = []
if '--set' in args:
    i = args.index('--set'); extra = args[i:]; args = args[:i]
binp, work, inp, rtrain, rhold = args[0], Path(args[1]), args[2], Path(args[3]), Path(args[4])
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

n = 0; npass = 0
for t in (0, .125, .25, .375, .5, .625, .75, .875, 1):
    ref = (rtrain if t in (0, .25, .5, .75, 1) else rhold) / f'tone_21_{t:g}_S4_-18_r1.wav'
    out = work / f'drt_{t:g}.wav'
    cmd = [binp, '--in', inp, '--out', str(out), '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet',
           '--set', 'preFxSecOn=1', '--set', 'drtOn=1', '--set', 'drtDist=5', '--set', 'drtLevel=5', '--set', f'drtFilter={10 * t:g}']
    for s in ('chug=0', 'stereoIn=0', 'tunerMute=0', 'revDark=0', 'ampUseNam=1', 'ampNormNam=1'): cmd += ['--set', s]
    cmd += extra
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
    o, rms, mx = cmp(fr(A.decode(out)[0]), fr(A.decode(ref)[0][LEAD:]))
    v = 'PASS' if rms <= 0.5 else 'FAIL'; n += 1; npass += v == 'PASS'
    print(f'{t:g}\t{"train" if t in (0,.25,.5,.75,1) else "hold"}\toff {o:+.2f}\trms {rms:.2f}\tmax {mx:.2f}\t{v}')
print(f'PASS {npass}/{n}')
