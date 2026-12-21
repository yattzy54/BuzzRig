#!/usr/bin/env python3
"""06-modern-fit2 · small-signal THD of the centre setting and the pluck windows (V3 / V8) of the core:
  uv run --offline --with numpy python3 docs/gojira-measurements/v3/iterations/06-modern-fit2-thd.py <fuzz_test> <work dir>   (from the repo root)"""
import csv, importlib.util, subprocess, sys
from pathlib import Path
import numpy as np
HERE=Path(__file__).parent
def load(name,file):
    spec=importlib.util.spec_from_file_location(name,HERE/file); m=importlib.util.module_from_spec(spec); spec.loader.exec_module(m); return m
e00=load('e00','00e-vintage.py'); base=e00.base
BIN=sys.argv[1]; WORK=Path(sys.argv[2]); WORK.mkdir(parents=True,exist_ok=True)
src=WORK/'p48lin.wav'; xx,sg=e00.probe(48000,src,True)
ref=[r for r in csv.DictReader(open(HERE/'00e-modern-linear.csv')) if r['sr']=='48000' and r['case']=='center']
out=WORK/'c.wav'; subprocess.run([BIN,'--render',str(src),str(out),'fuzz=50','bass=0','treble=0','level=0','mode=1'],check=True)
y=base.read_wav(out)[1]; rows={s[0]:e00.metrics(xx,y,48000,s) for s in sg}
rr={r['segment']:r for r in ref}
for l in (-84,-72,-60):
    k='200_%d'%l; c=rows[k]; r=rr[k]
    print(l,'rms %.1f/%.1f thd %.1f/%.1f h2 %.1f/%.1f h3 %.1f/%.1f h4 %.1f/%.1f h5 %.1f/%.1f'%(c['output_rms_db'],float(r['output_rms_db']),c['thd_db'],float(r['thd_db']),c['h2_dbc'],float(r['h2_dbc']),c['h3_dbc'],float(r['h3_dbc']),c['h4_dbc'],float(r['h4_dbc']),c['h5_dbc'],float(r['h5_dbc'])))
print('plucks (cand-ref dB) windows 0_0.02, 0.02_0.1, 0.1_0.3')
def fv(r,k): return float(r[k])
for note in ('51.913','55','61.735'):
    for lv in ('-30','-18'):
        c=rows[f'pluck_{note}_{lv}']; r=rr[f'pluck_{note}_{lv}']
        print(note,lv,[ '%.1f (%.1f/%.1f)'%(c[f'output_rms_{w}']-fv(r,f'output_rms_{w}'),c[f'output_rms_{w}'],fv(r,f'output_rms_{w}')) for w in ('0_0.02','0.02_0.1','0.1_0.3')])
