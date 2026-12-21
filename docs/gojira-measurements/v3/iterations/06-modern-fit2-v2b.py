#!/usr/bin/env python3
"""06-modern-fit2 · 200 Hz level series (output RMS, THD, H2, H3) of the core vs the reference per knob case:
  uv run --offline --with numpy python3 docs/gojira-measurements/v3/iterations/06-modern-fit2-v2b.py <fuzz_test> <work dir> center fuzz0 ...  (from the repo root)"""
import csv, importlib.util, subprocess, sys, math
from pathlib import Path
import numpy as np
HERE=Path(__file__).parent
def load(name,file):
    spec=importlib.util.spec_from_file_location(name,HERE/file); m=importlib.util.module_from_spec(spec); spec.loader.exec_module(m); return m
e00=load('e00','00e-vintage.py'); base=e00.base
BIN=sys.argv[1]; WORK=Path(sys.argv[2]); WORK.mkdir(parents=True,exist_ok=True)
src=WORK/'p48.wav'; xx,sg=e00.probe(48000,src,False)
ref=[r for r in csv.DictReader(open(HERE/'00e-modern-metrics.csv')) if r['sr']=='48000']
def knob(case):
    d=dict(fuzz=50,bass=0.0,treble=0.0,level=0.0)
    for key in ('fuzz','bass','treble'):
        if case.startswith(key):
            p=float(case[len(key):]); d[key]=p if key=='fuzz' else (p/100-0.5)*24
    return d
for case in sys.argv[3:]:
    out=WORK/f'{case}.wav'; subprocess.run([BIN,'--render',str(src),str(out)]+[f'{k}={v}' for k,v in knob(case).items()]+['mode=1'],check=True)
    y=base.read_wav(out)[1]; rows={s[0]:e00.metrics(xx,y,48000,s) for s in sg}
    rr={r['segment']:r for r in ref if r['case']==case}
    print(case)
    for l in (-60,-48,-36,-30,-24,-18,-12,-6):
        k='200_%d'%l; c=rows[k]; r=rr[k]
        print('  %4d rms %6.1f/%6.1f (%+.1f)  thd %6.1f/%6.1f  h2 %6.1f/%6.1f h3 %6.1f/%6.1f'%(l,c['output_rms_db'],float(r['output_rms_db']),c['output_rms_db']-float(r['output_rms_db']),c['thd_db'],float(r['thd_db']),c['h2_dbc'],float(r['h2_dbc']),c['h3_dbc'],float(r['h3_dbc'])))
