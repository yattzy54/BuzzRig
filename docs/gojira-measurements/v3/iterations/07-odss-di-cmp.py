#!/usr/bin/env python3
"""07-od-small-signal real-DI comparison against Gojira X at LOW Drive (0, 1, 2.5; Tone 5; refs from 07-odss-di-ref.py: di_{A01,A06}_d{0,0.1,0.25}.wav + in_*_lead.wav). Usage (repo root): python3 -I 07-od-di-cmp.py BASE_RENDER CAND_RENDER WORK_DIR REF_DI_DIR
REF_DI_DIR from 07-od-di-ref.py (di_{A01,A06}_t{0,0.5,1}.wav + in_*_lead.wav). OD Drive 5, Level 5, Tone 0/5/10, 20 s of DI A01 and A06.
Per case: overall RMS delta vs the reference (dB) and the 1/3-octave long-term spectrum difference (Welch, archive _bands; 100 Hz-10 kHz, level offset
removed -> rms and max, plus the offset itself = level delta), for the base and the candidate."""
import importlib.util, math, subprocess, sys
from pathlib import Path
REG = Path('docs/archive/regression/regress.py').resolve(); a = sys.argv[1:]; sys.argv = [str(REG)]
spec = importlib.util.spec_from_file_location('regress', REG); m = importlib.util.module_from_spec(spec); sys.modules['regress'] = m; spec.loader.exec_module(m)
A = m.A; base, cand, work, ref = a[0], a[1], Path(a[2]), Path(a[3]); work.mkdir(parents=True, exist_ok=True)
LEAD = 72000
def bands(x): return m._bands(x)
def stats(x):
    import array
    x = array.array('f', x); return 20 * math.log10(max(math.sqrt(sum(v * v for v in x) / len(x)), 1e-9)), bands(x)
FC = list(m.DI_BANDS)
def cmpb(b1, b2):
    d = [p - q for p, q, f in zip(b1, b2, FC) if 100 <= f <= 10000]; off = sorted(d)[len(d) // 2]
    return off, math.sqrt(sum((v - off) ** 2 for v in d) / len(d)), max(abs(v - off) for v in d)
print('DI\tDrive\tbase: dRMS  spec_rms  max | cand: dRMS  spec_rms  max')
for k in ('A01', 'A06'):
    inp = ref / f'in_{k}_lead.wav'
    for t in (0, 0.1, 0.25):
        r = A.decode(ref / f'di_{k}_d{t:g}.wav')[0]; rr, rb = stats(r[LEAD:])
        res = {}
        for tag, exe in (('base', base), ('cand', cand)):
            out = work / f'{k}_{tag}_{t:g}.wav'
            cmd = [exe, '--in', str(inp), '--out', str(out), '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet',
                   '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', f'odDrive={10*t:g}', '--set', 'odLevel=5', '--set', 'odTone=5']
            for s in ('chug=0', 'stereoIn=0', 'tunerMute=0', 'revDark=0', 'ampUseNam=1', 'ampNormNam=1'): cmd += ['--set', s]
            subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
            o = A.decode(out)[0]; ro, bo = stats(o[LEAD:LEAD + len(r) - LEAD])
            res[tag] = (ro - rr,) + cmpb(bo, rb)[1:]
        print(f'{k}\t{10*t:g}\t{res["base"][0]:+.2f}  {res["base"][1]:.2f}  {res["base"][2]:.2f} | {res["cand"][0]:+.2f}  {res["cand"][1]:.2f}  {res["cand"][2]:.2f}', flush=True)
