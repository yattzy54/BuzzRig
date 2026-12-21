#!/usr/bin/env python3
"""07-s4 · render the six S4 pedal cases with build/buzzrig_render (same settings as archive regress.py S4Drive).
Usage (repo root): python3 07-s4-ours.py INPUT_WAV OUT_DIR [BLOCK] [RENDERER]"""
import subprocess, sys
from pathlib import Path
inp, out = sys.argv[1], Path(sys.argv[2]); out.mkdir(parents=True, exist_ok=True)
block = sys.argv[3] if len(sys.argv) > 3 else '512'
exe = sys.argv[4] if len(sys.argv) > 4 else 'build/buzzrig_render'
common = ['preFxSecOn=1', 'chug=0', 'stereoIn=0', 'tunerMute=0', 'revDark=0', 'ampUseNam=1', 'ampNormNam=1']
cases = {}
for v, k in (('0', 0), ('0.5', 5), ('1', 10)):
    cases[f'pedal_17_{v}_S4_-18'] = ['odOn=1', f'odDrive={k}', 'odLevel=5', 'odTone=5']
    cases[f'pedal_21_{v}_S4_-18'] = ['drtOn=1', f'drtDist={k}', 'drtLevel=5', 'drtFilter=5']
for name, sets in cases.items():
    cmd = [exe, '--in', inp, '--out', str(out / f'{name}_plugin_f_c0.wav'), '--all-off', '--block', block, '--tail-sec', '0',
           '--compensate-latency', '--quiet']
    for s in common[:1] + sets + common[1:]:
        cmd += ['--set', s]
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
