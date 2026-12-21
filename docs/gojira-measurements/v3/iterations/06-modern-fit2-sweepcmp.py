#!/usr/bin/env python3
"""06-modern-fit2 · error table of the C++ core vs Rabea X Modern per knob case and level (writes errors.json for the closed-loop calibration):
  uv run --offline --with numpy python3 docs/gojira-measurements/v3/iterations/06-modern-fit2-sweepcmp.py <fuzz_test> <work dir> center bass0 ..."""
import csv, importlib.util, subprocess, sys, math
from pathlib import Path
import numpy as np
HERE=Path(__file__).parent
def load(name,file):
    spec=importlib.util.spec_from_file_location(name,HERE/file); m=importlib.util.module_from_spec(spec); spec.loader.exec_module(m); return m
e00=load('e00','00e-vintage.py'); base=e00.base; ref06=load('ref06','06-vintage-ref.py')
BIN=sys.argv[1]; WORK=Path(sys.argv[2]); WORK.mkdir(parents=True,exist_ok=True)
x,segs=ref06.build(); src=WORK/'sweep.wav'; base.write_wav_f32(src,x,x,48000)
R=[r for fn in ('06-modern-ref.csv','06-modern-ref-heldout.csv','06-modern-fit2-anchors.csv','06-modern-fit2-fuzzlo.csv','06-modern-fit2-validate.csv') if (HERE/fn).exists() for r in csv.DictReader(open(HERE/fn))]
def level_db(p): return 50*math.log10(p/50) if p>0 else -99
def knob(case):
    d=dict(fuzz=50,bass=0.0,treble=0.0,level=0.0)
    for key in d:
        if case.startswith(key):
            p=float(case[len(key):])
            d[key]=p if key=='fuzz' else (level_db(p) if key=='level' else (p/100-0.5)*24)
    return d
F=ref06.FREQS
import json as _j
DUMP={}
for case in sys.argv[3:]:
    kn=knob(case); out=WORK/f'{case}.wav'
    subprocess.run([BIN,'--render',str(src),str(out)]+[f'{k}={v}' for k,v in kn.items()]+['mode=1'],check=True)
    y=base.read_wav(out)[1]
    cand={}
    for meta,s,n in segs:
        if meta[0]=='long': continue
        f,lv=meta; seg=y[s+round(.1*48000):s+round(.2*48000)]
        dc,amps=ref06.fit(seg,f); cand[(f,lv)]=20*np.log10(max(amps[0],1e-12))-lv
    ref={(int(r['f']),int(r['level'])):float(r['gain_db']) for r in R if r['case']==case and not r['f'].startswith('long')}
    print(case)
    for lv in (-84,-36,-12):
        if (F[0],lv) not in ref: continue
        e=[cand[(f,lv)]-ref[(f,lv)] for f in F]
        print('%4d'%lv,' '.join('%5.1f'%v for v in e[::1]),' max %.2f'%max(abs(np.array(e)))); DUMP.setdefault(case,{})[str(lv)]=e

_j.dump(DUMP,open(WORK/'errors.json','w'))
