#!/usr/bin/env python3
"""07-od-small-signal eval (07-odlf-eval.py with the S4 inputs taken from $ODSS_SYN, which also holds S4_-48 / S4_-27 = S4_-18 scaled by ffmpeg volume; cases name the stem; verdict also needs |offset| <= 0.5 dB).
07-od-drive-lf eval. Usage (repo root): python3 -I 07-odlf-eval.py BIN WORK CASES.tsv [--dump curves.json] [--set id=v ...]
CASES.tsv rows: name<TAB>kind<TAB>drive01<TAB>tone01<TAB>input_stem (any S4_-NN in $ODSS_SYN)<TAB>ref_wav[<TAB>level01 (default 0.5)]   (ref has 1.5 s lead)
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
import os
SYN = Path(os.environ['ODSS_SYN'])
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

def hr(l):
    """median harmonic/fundamental and inharmonic/fundamental (dB) in LF (<300 Hz), MID (300-2000), HF (>2000) bands of the 65 Hz-8 kHz sweep"""
    rows = m._s4_split(m._s4_power(l), F0); out = {}
    for name, lo, hi in (('LF', 65, 300), ('MID', 300, 2000), ('HF', 2000, 8000)):
        h = [10 * math.log10(max(eh, 1e-30) / ef) for (f, ef, eh, ei, _) in rows if lo <= f < hi and ef > 0]
        i = [10 * math.log10(max(ei, 1e-30) / ef) for (f, ef, eh, ei, _) in rows if lo <= f < hi and ef > 0]
        out[name] = (statistics.median(h), statistics.median(i))
    return out

def cmp(a, b):
    ks = sorted(k for k in a if k in b); d = [a[k] - b[k] for k in ks]; off = statistics.median(d)
    res = {k: a[k] - b[k] - off for k in ks}
    lf = [res[k] for k in ks if 65 * 2 ** (k / 6) <= 131]
    return off, math.sqrt(sum(x * x for x in res.values()) / len(res)), max(abs(x) for x in res.values()), sum(lf) / len(lf), max(abs(x) for x in lf)

def render(drive, tone, stem, out, level=5.0):
    cmd = [binp, '--in', str(SYN / f'{stem}.wav'), '--out', str(out), '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet',
           '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', f'odDrive={drive:g}', '--set', f'odLevel={level:g}', '--set', f'odTone={tone:g}']
    for s in ('chug=0', 'stereoIn=0', 'tunerMute=0', 'revDark=0', 'ampUseNam=1', 'ampNormNam=1'): cmd += ['--set', s]
    subprocess.run(cmd + extra, check=True, stdout=subprocess.DEVNULL)

n = npass = 0; curves = {}
for line in cases_f.read_text().splitlines():
    if not line.strip() or line.startswith('#'): continue
    cols = line.split('\t'); name, kind, drive, tone, stem, ref = cols[:6]; drive = float(drive); tone = float(tone); ref = Path(ref); level01 = float(cols[6]) if len(cols) > 6 else 0.5
    if not ref.exists(): print(name, kind, 'NO REF'); continue
    out = work / f'od_{name}.wav'; render(10 * drive, 10 * tone, stem, out, 10 * level01)
    lo, lr = A.decode(out)[0], A.decode(ref)[0][LEAD:]
    co, cr = fr(lo, stem), fr(lr, stem); ho, hrf = hr(lo), hr(lr)
    hs = ' '.join(f"{b}:h{ho[b][0]-hrf[b][0]:+.1f}/i{ho[b][1]-hrf[b][1]:+.1f}" for b in ho)
    o, rms, mx, lf, lfm = cmp(co, cr); v = 'PASS' if rms <= 0.5 and abs(o) <= 0.5 else 'FAIL'; n += 1; npass += v == 'PASS'
    curves[name] = {'ours': co, 'ref': cr, 'harm_ours': ho, 'harm_ref': hrf}
    print(f'{name}\t{kind}\tdrive {drive*10:g}\toff {o:+.2f}\trms {rms:.2f}\tmax {mx:.2f}\tlf {lf:+.2f}\tlfmax {lfm:.2f}\tharm(ours-ref dB) {hs}\t{v}', flush=True)
print(f'PASS {npass}/{n}')
if dump: Path(dump).write_text(json.dumps(curves))
