#!/usr/bin/env python3
"""07-od-small-signal · single-tone harmonics (S3 segments 220 Hz / 1 kHz at several levels) of the OD vs the archived Gojira X captures pedal_17_<Dist>_0.5.wav.
Usage (repo root): python3 -I 07-odss-h23.py BIN1[,BIN2..] WORK_DIR. Prints per segment fundamental, H2, H3, THD (dBc) for the reference and every binary; Tone 5, Level 5."""
import importlib.util, subprocess, sys
from pathlib import Path
REG = Path('docs/archive/regression/regress.py').resolve(); a = sys.argv[1:]; sys.argv = [str(REG)]
spec = importlib.util.spec_from_file_location('regress', REG); m = importlib.util.module_from_spec(spec); sys.modules['regress'] = m; spec.loader.exec_module(m)
A = m.A; bins = a[0].split(','); work = Path(a[1]); work.mkdir(parents=True, exist_ok=True)
S3 = Path('docs/archive/v2/inputs/synthetic/S3.wav'); REF = Path('docs/archive/v2/runs/2026-12-19-v2/raw/reference')
for dist in (0, 0.25, 0.5, 1):
    refp = REF / f'pedal_17_{dist:g}_0.5.wav'
    if not refp.exists(): print('no ref', refp); continue
    rows = {'ref': m._cov_s3(A.decode(str(refp))[0])}
    for b in bins:
        out = work / f'h23_{Path(b).name}_{dist:g}.wav'
        cmd = [b, '--in', str(S3), '--out', str(out), '--all-off', '--block', '512', '--tail-sec', '0', '--compensate-latency', '--quiet', '--set', 'preFxSecOn=1',
               '--set', 'odOn=1', '--set', f'odDrive={10*dist:g}', '--set', 'odLevel=5', '--set', 'odTone=5']
        for s_ in ('chug=0', 'stereoIn=0', 'tunerMute=0', 'revDark=0', 'ampUseNam=1', 'ampNormNam=1'): cmd += ['--set', s_]
        subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL); rows[Path(b).name] = m._cov_s3(A.decode(str(out))[0])
    print(f'--- Drive {10*dist:g}: per segment (Hz, dBFS in): fund | H2 | H3 | THD   [{" / ".join(rows)}]')
    for key in sorted(rows['ref']):
        if key[1] is None or key[1] < -66: continue
        def f(r, k):
            d = rows[r].get(key, {})
            return d.get(k, float('nan'))
        print(f'{key[0]:6g} {key[1]:4d} | ' + ' | '.join(' / '.join(f'{f(r, k):6.1f}' for r in rows) for k in ('fund', 'h2', 'h3', 'thd')))
