#!/usr/bin/env python3
"""09-hq-attack: attack delay of the legato solo tr_m12_A01 (HQ = Ultra, formant 35, -12 st).
Usage: 09-hq-attack-a01.py WORKDIR PITCH_CLI INPUT_WAV REFERENCE_WAV   (analysers of archive/regression/regress.py)"""
import sys, subprocess, importlib.util, hashlib
from pathlib import Path

sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location('hqa', Path(__file__).resolve().with_name('09-hq-attack-all.py'))
hqa = importlib.util.module_from_spec(spec); spec.loader.exec_module(hqa)

W = Path(sys.argv[1]).resolve(); cli = sys.argv[2]; src, ref = Path(sys.argv[3]), Path(sys.argv[4])
rg = hqa.load_regress(W)
inp = rg.to_float_wav(src, W / 'a01-in.wav')
out = W / 'a01-cand.wav'
subprocess.run([cli, str(inp), str(out), '-12', 'ultra', '35', '100', '0'], check=True, capture_output=True)
for p in (src, ref, out):
    print('sha256', hashlib.sha256(p.read_bytes()).hexdigest(), p.name)
fi, fr, fc = (rg.di_features(str(p)) for p in (inp, ref, out))
n = min(len(f['hf_db']) for f in (fi, fr, fc))
ons = rg.di_onsets(fi['hf_db'][:n])
print(f'onsets on input (hf_db): {len(ons)}')
print('t_s in_hf | ref_lag ref_c | cand_lag cand_c | cand_lag_ext cand_c_ext | diff(c-r)')
f = lambda v: 'None' if v is None else f'{v:.2f}'
for o in ons:
    rg.DI_LAG_MIN = -2
    (dr, cr), (dc, cc) = rg.attack_delay(fi['hf_db'], fr['hf_db'], o), rg.attack_delay(fi['hf_db'], fc['hf_db'], o)
    rg.DI_LAG_MIN = -12
    de, ce = rg.attack_delay(fi['hf_db'], fc['hf_db'], o)
    d = None if dr is None or dc is None else dc - dr
    print(f"{o/1000:.3f} {fi['hf_db'][o+5]:.1f} | {f(dr)} {cr:.2f} | {f(dc)} {cc:.2f} | {f(de)} {ce:.2f} | {f(d)}")
