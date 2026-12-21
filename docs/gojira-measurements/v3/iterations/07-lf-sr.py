#!/usr/bin/env python3
"""07-drt-lf sample-rate check. Usage (repo root): python3 -I 07-lf-sr.py BIN WORK_DIR
S4_-18 resampled by ffmpeg to 44.1/96 kHz, rendered by BIN at that rate (Filter 5, Level 5, Dist 0/5/10), resampled back to 48 kHz,
measured with the archive S4Drive FR method against the Gojira X 48 kHz capture (fr_rms, offset removed; level_delta)."""
import importlib.util, math, statistics, subprocess, sys
from pathlib import Path
REG = Path('docs/archive/regression/regress.py').resolve(); a = sys.argv[1:]; sys.argv = [str(REG)]
spec = importlib.util.spec_from_file_location('regress', REG); m = importlib.util.module_from_spec(spec); sys.modules['regress'] = m; spec.loader.exec_module(m)
A = m.A; binp, work = a[0], Path(a[1]); work.mkdir(parents=True, exist_ok=True)
REF = Path('docs/archive/v2/runs/2026-12-19-v2/raw/reference'); src = Path('docs/archive/v2/inputs/synthetic/S4_-18.wav')
def fr(l):
    F, IN = m._s4_input(); rows = m._s4_split(m._s4_power(l), F); bins = {}
    for (f, ef, *_), ie in zip(rows, IN):
        if 65 <= f <= 8000 and ef > 0 and ie[1] > 0: bins.setdefault(round(6 * math.log2(f / 65)), []).append(10 * math.log10(ef / ie[1]))
    return {b: statistics.median(v) for b, v in bins.items()}
for sr in (44100, 48000, 96000):
    inp = work / f'in_{sr}.wav'
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', str(src), '-ar', str(sr), '-c:a', 'pcm_f32le', str(inp)], check=True)
    for d in (0, 0.5, 1):
        out = work / f'o_{sr}_{d:g}.wav'; back = work / f'b_{sr}_{d:g}.wav'
        cmd = [binp, '--in', str(inp), '--out', str(out), '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet',
               '--set', 'preFxSecOn=1', '--set', 'drtOn=1', '--set', f'drtDist={10*d:g}', '--set', 'drtLevel=5', '--set', 'drtFilter=5']
        for s in ('chug=0', 'stereoIn=0', 'tunerMute=0', 'revDark=0', 'ampUseNam=1', 'ampNormNam=1'): cmd += ['--set', s]
        subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', str(out), '-ar', '48000', '-c:a', 'pcm_f32le', str(back)], check=True)
        o = A.decode(back)[0]; r = A.decode(REF / f'pedal_21_{d:g}_S4_-18.wav')[0]
        n = min(len(o), len(r)); o, r = o[:n], r[:n]
        x, y = fr(o), fr(r); ks = [k for k in sorted(x) if k in y]; dv = [x[k] - y[k] for k in ks]; off = statistics.median(dv)
        rms = math.sqrt(sum((v - off) ** 2 for v in dv) / len(dv)); lv = A.db(A.rms(o)) - A.db(A.rms(r))
        ok = rms <= 0.5 and abs(lv) <= 1
        print(f'{sr}\tDist {10*d:g}\tfr_rms {rms:.3f}\toffset {off:+.2f}\tlevel_delta {lv:+.2f}\t{"PASS" if ok else "FAIL"}', flush=True)
