#!/usr/bin/env python3
"""07-od-drive-lf eval. Usage (repo root): python3 -I 07-odlf-eval.py BIN WORK CASES.tsv [--dump curves.json] [--set id=v ...]
CASES.tsv rows: name<TAB>kind<TAB>drive01<TAB>tone01<TAB>input_stem(S4_-18|S4_-36|S4_-6)<TAB>ref_wav   (ref has 1.5 s lead)
Same method as 07-od-eval.py (archive S4Drive: STFT 2048 Nuttall, 1/6 oct 65 Hz-8 kHz, median offset removed, fr_rms/fr_max).
Extra: lf = mean(ours-ref-offset) over 65-130 Hz (the criterion-free diagnostic of this card), lf_max = max |.| over 65-130 Hz."""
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
binp, work, cases_f = args[0], Path(args[1]), Path(args[2])
work.mkdir(parents=True, exist_ok=True)
SYN = Path('docs/archive/v2/inputs/synthetic')
F0, _ = m._s4_input()
IN_CACHE = {}
def inp_split(stem):
    if stem not in IN_CACHE:
        IN_CACHE[stem] = m._s4_split(m._s4_power(A.decode(str(SYN / f'{stem}.wav'))[0]), F0)
    return IN_CACHE[stem]

def fr(l, stem):
    rows = m._s4_split(m._s4_power(l), F0); IN = inp_split(stem); bins = {}
    for (f, ef, *_), ie in zip(rows, IN):
        if 65 <= f <= 8000 and ef > 0 and ie[1] > 0:
            bins.setdefault(round(6 * math.log2(f / 65)), []).append(10 * math.log10(ef / ie[1]))
    return {b: statistics.median(v) for b, v in bins.items()}

def cmp(a, b):
    ks = sorted(k for k in a if k in b); d = [a[k] - b[k] for k in ks]; off = statistics.median(d)
    res = {k: a[k] - b[k] - off for k in ks}
    lf = [res[k] for k in ks if 65 * 2 ** (k / 6) <= 131]
    return off, math.sqrt(sum(x * x for x in res.values()) / len(res)), max(abs(x) for x in res.values()), sum(lf) / len(lf), max(abs(x) for x in lf)

def render(drive, tone, stem, out):
    cmd = [binp, '--in', str(SYN / f'{stem}.wav'), '--out', str(out), '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet',
           '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', f'odDrive={drive:g}', '--set', 'odLevel=5', '--set', f'odTone={tone:g}']
    for s in ('chug=0', 'stereoIn=0', 'tunerMute=0', 'revDark=0', 'ampUseNam=1', 'ampNormNam=1'): cmd += ['--set', s]
    subprocess.run(cmd + extra, check=True, stdout=subprocess.DEVNULL)

n = npass = 0; curves = {}
for line in cases_f.read_text().splitlines():
    if not line.strip() or line.startswith('#'): continue
    name, kind, drive, tone, stem, ref = line.split('\t'); drive = float(drive); tone = float(tone); ref = Path(ref)
    if not ref.exists(): print(name, kind, 'NO REF'); continue
    out = work / f'od_{name}.wav'; render(10 * drive, 10 * tone, stem, out)
    co, cr = fr(A.decode(out)[0], stem), fr(A.decode(ref)[0][LEAD:], stem)
    o, rms, mx, lf, lfm = cmp(co, cr); v = 'PASS' if rms <= 0.5 else 'FAIL'; n += 1; npass += v == 'PASS'
    curves[name] = {'ours': co, 'ref': cr}
    print(f'{name}\t{kind}\tdrive {drive*10:g}\toff {o:+.2f}\trms {rms:.2f}\tmax {mx:.2f}\tlf {lf:+.2f}\tlfmax {lfm:.2f}\t{v}', flush=True)
print(f'PASS {npass}/{n}')
if dump: Path(dump).write_text(json.dumps(curves))
