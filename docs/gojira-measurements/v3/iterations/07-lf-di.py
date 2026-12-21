#!/usr/bin/env python3
"""07-drt-lf real-DI check. Usage (repo root): python3 -I 07-lf-di.py BASE_BIN CAND_BIN WORK_DIR
Real DI (docs/archive/v2/ab-verification/work/in/DI_*.wav), DRT on, Level 5, Filter 5, Dist 0/3/5/10, Live/512, 48 kHz.
Per case base -> candidate: total RMS, RMS below 80 Hz (ffmpeg 2-pole lowpass), peak, and DRT off bit-identity."""
import hashlib, subprocess, sys
from pathlib import Path
import importlib.util
REG = Path('docs/archive/regression/regress.py').resolve(); a = sys.argv[1:]; sys.argv = [str(REG)]
spec = importlib.util.spec_from_file_location('regress', REG); m = importlib.util.module_from_spec(spec); sys.modules['regress'] = m; spec.loader.exec_module(m); A = m.A
base, cand, work = a[0], a[1], Path(a[2]); work.mkdir(parents=True, exist_ok=True)
DIS = sorted(Path('docs/archive/v2/ab-verification/work/in').glob('DI_*.wav'))
def render(exe, src, out, dist, on=1):
    cmd = [exe, '--in', str(src), '--out', str(out), '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet',
           '--set', 'preFxSecOn=1', '--set', f'drtOn={on}', '--set', f'drtDist={dist}', '--set', 'drtLevel=5', '--set', 'drtFilter=5']
    for s in ('chug=0', 'stereoIn=0', 'tunerMute=0', 'revDark=0', 'ampUseNam=1', 'ampNormNam=1'): cmd += ['--set', s]
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
def lows(p):
    t = p.with_suffix('.lp.wav')
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', str(p), '-af', 'lowpass=f=80:poles=2', '-c:a', 'pcm_f32le', str(t)], check=True)
    return A.db(A.rms(A.decode(t)[0]))
def sha(p): return hashlib.sha256(p.read_bytes()).hexdigest()[:12]
print('di\tDist\tRMS base->cand (dBFS)\t<80 Hz base->cand\tpeak base->cand')
for di in DIS:
    for d in (0, 3, 5, 10):
        o = []
        for tag, exe in (('b', base), ('c', cand)):
            out = work / f'{di.stem}_{d}_{tag}.wav'; render(exe, di, out, d); x = A.decode(out)[0]
            o.append((A.db(A.rms(x)), lows(out), A.db(max(abs(v) for v in x))))
        print(f'{di.stem}\t{d}\t{o[0][0]:.2f}->{o[1][0]:.2f}\t{o[0][1]:.2f}->{o[1][1]:.2f}\t{o[0][2]:.2f}->{o[1][2]:.2f}')
    ob, oc = work / f'{di.stem}_off_b.wav', work / f'{di.stem}_off_c.wav'; render(base, di, ob, 5, 0); render(cand, di, oc, 5, 0)
    print(f'{di.stem}\tDRT off bit-identical: {sha(ob) == sha(oc)}')
