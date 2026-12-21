#!/usr/bin/env python3
"""06-modern-fit2 · real-DI (A01) output RMS / peak of the core vs the reference for all knob anchors (independent of the fits):
  uv run --offline --with numpy python3 docs/gojira-measurements/v3/iterations/06-modern-fit2-dicmp.py <new bin> <old bin> <work dir>   (run from the repo root)"""
import csv, importlib.util, subprocess, sys
from pathlib import Path
import numpy as np
HERE=Path(__file__).parent
def load(name,file):
    spec=importlib.util.spec_from_file_location(name,HERE/file); m=importlib.util.module_from_spec(spec); spec.loader.exec_module(m); return m
e00=load('e00','00e-vintage.py'); base=e00.base
NEW,OLD,WORK=sys.argv[1],sys.argv[2],Path(sys.argv[3]); WORK.mkdir(parents=True,exist_ok=True)
src=WORK/'p48.wav'; xx,sg=e00.probe(48000,src,False)
ref=[r for r in csv.DictReader(open(HERE/'00e-modern-metrics.csv')) if r['sr']=='48000']
def knob(case):
    d=dict(fuzz=50,bass=0.0,treble=0.0,level=0.0)
    for key in ('fuzz','bass','treble'):
        if case.startswith(key):
            p=float(case[len(key):]); d[key]=p if key=='fuzz' else (p/100-0.5)*24
    return d
print('case      |  DI rms new/old/ref   |  DI peak new/old/ref | crest err new/old')
for case in ('center','fuzz0','fuzz25','fuzz75','fuzz100','bass0','bass25','bass75','bass100','treble0','treble25','treble75','treble100'):
    r=[x for x in ref if x['case']==case and x['segment']=='di'][0]; vals=[]
    for tag,b in (('new',NEW),('old',OLD)):
        out=WORK/f'{case}_{tag}.wav'; subprocess.run([b,'--render',str(src),str(out)]+[f'{k}={v}' for k,v in knob(case).items()]+['mode=1'],check=True)
        y=base.read_wav(out)[1]; m=e00.metrics(xx,y,48000,[s for s in sg if s[0]=='di'][0]); vals.append((m['output_rms_db'],m['peak_db']))
    rr,rp=float(r['output_rms_db']),float(r['peak_db'])
    print('%-9s | %6.1f %6.1f %6.1f | %6.1f %6.1f %6.1f | %5.1f %5.1f'%(case,vals[0][0],vals[1][0],rr,vals[0][1],vals[1][1],rp,(vals[0][1]-vals[0][0])-(rp-rr),(vals[1][1]-vals[1][0])-(rp-rr)))
