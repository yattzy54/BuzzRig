#!/usr/bin/env python3
"""07-od-drive-lf sample-rate / block check (derived from 07-od-sr.py). Usage (repo root): python3 -I 07-odlf-sr.py BIN WORK_DIR REF_CASES.tsv (rows of 07-odlf-eval.py, S4_-18 rows only)
S4_-18 resampled by ffmpeg to 44.1/96 kHz (and 48 kHz with blocks 64/1024), rendered at OD Drive 5, Level 5, Tone 0/2.5/5/7.5/10, resampled back to
48 kHz, measured with the archive S4Drive FR method against the Gojira X 48 kHz capture (fr_rms offset removed <= 0.5 dB; |offset| shown)."""
import importlib.util, math, statistics, subprocess, sys
from pathlib import Path
REG = Path('docs/archive/regression/regress.py').resolve(); a = sys.argv[1:]; sys.argv = [str(REG)]
spec = importlib.util.spec_from_file_location('regress', REG); m = importlib.util.module_from_spec(spec); sys.modules['regress'] = m; spec.loader.exec_module(m)
A = m.A; binp, work, ref = a[0], Path(a[1]), Path(a[2]); work.mkdir(parents=True, exist_ok=True)
src = Path('docs/archive/v2/inputs/synthetic/S4_-18.wav'); LEAD = 72000
def fr(l):
    F, IN = m._s4_input(); rows = m._s4_split(m._s4_power(l), F); bins = {}
    for (f, ef, *_), ie in zip(rows, IN):
        if 65 <= f <= 8000 and ef > 0 and ie[1] > 0: bins.setdefault(round(6 * math.log2(f / 65)), []).append(10 * math.log10(ef / ie[1]))
    return {b: statistics.median(v) for b, v in bins.items()}
fails = 0
for sr, block in ((44100, 512), (48000, 64), (48000, 1024), (96000, 512)):
    inp = work / f'in_{sr}.wav'
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', str(src), '-ar', str(sr), '-c:a', 'pcm_f32le', str(inp)], check=True)
    for line in Path(ref).read_text().splitlines():
        name, kind, drive, tone, stem, rf = line.split('\t')
        if stem != 'S4_-18': continue
        drive = float(drive); t = float(tone)
        out = work / f'o_{sr}_{block}_{name}.wav'; back = work / f'b_{sr}_{block}_{name}.wav'
        cmd = [binp, '--in', str(inp), '--out', str(out), '--all-off', '--block', str(block), '--tail-sec', '0', '--compensate-latency', '--quiet',
               '--set', 'preFxSecOn=1', '--set', 'odOn=1', '--set', f'odDrive={10*drive:g}', '--set', 'odLevel=5', '--set', f'odTone={10*t:g}']
        for s_ in ('chug=0', 'stereoIn=0', 'tunerMute=0', 'revDark=0', 'ampUseNam=1', 'ampNormNam=1'): cmd += ['--set', s_]
        subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', str(out), '-ar', '48000', '-c:a', 'pcm_f32le', str(back)], check=True)
        o = A.decode(back)[0]; r = A.decode(Path(rf))[0][LEAD:]
        n = min(len(o), len(r)); x, y = fr(o[:n]), fr(r[:n]); ks = [k for k in sorted(x) if k in y]; dv = [x[k] - y[k] for k in ks]; off = statistics.median(dv)
        rms = math.sqrt(sum((v - off) ** 2 for v in dv) / len(dv)); ok = rms <= 0.5 and abs(off) <= 1; fails += not ok
        print(f'{sr}\tblock {block}\t{name}\tfr_rms {rms:.3f}\toffset {off:+.2f}\t{"PASS" if ok else "FAIL"}', flush=True)
print('FAILS', fails)
