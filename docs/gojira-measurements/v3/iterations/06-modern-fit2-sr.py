#!/usr/bin/env python3
"""06-modern-fit2 · gain consistency of the core at 44.1/96/192 kHz against 48 kHz at three levels and four knob settings:
  uv run --offline --with numpy python3 docs/gojira-measurements/v3/iterations/06-modern-fit2-sr.py <fuzz_test> <work dir>"""
import importlib.util,subprocess,sys,numpy as np
from pathlib import Path
spec=importlib.util.spec_from_file_location('e00','00e-vintage.py'); e00=importlib.util.module_from_spec(spec); spec.loader.exec_module(e00); base=e00.base
BIN=sys.argv[1]; W=Path(sys.argv[2]); W.mkdir(parents=True,exist_ok=True)
FR=[40,100,250,630,1600,4000,8000]; LV=[-84,-48,-12]
def fit(y,f,sr):
    t=np.arange(len(y))/sr; A=np.stack([np.sin(2*np.pi*f*t),np.cos(2*np.pi*f*t),np.ones_like(t)],1); a=np.linalg.lstsq(A,y,rcond=None)[0]; return 20*np.log10(np.hypot(a[0],a[1]))
res={}
for sr in (44100,48000,96000,192000):
    parts=[np.zeros(sr//2)]; pos=[]; n=int(.3*sr)
    for lv in LV:
        for f in FR:
            t=np.arange(n)/sr; x=np.sin(2*np.pi*f*t)*10**(lv/20); k=int(.005*sr); x[:k]*=np.linspace(0,1,k); x[-k:]*=np.linspace(1,0,k); pos.append((f,lv,sum(len(p) for p in parts))); parts.append(x)
    x=np.concatenate(parts+[np.zeros(sr//4)]); src=W/f'in{sr}.wav'; base.write_wav_f32(src,x,x,sr)
    for case,args in (('center',['fuzz=50','bass=0','treble=0']),('bass0',['fuzz=50','bass=-12','treble=0']),('treble100',['fuzz=50','bass=0','treble=12']),('fuzz100',['fuzz=100','bass=0','treble=0'])):
        out=W/f'o{sr}_{case}.wav'; subprocess.run([BIN,'--render',str(src),str(out),'mode=1']+args,check=True)
        y=base.read_wav(out)[1]
        res[(sr,case)]={(f,lv):fit(y[s+int(.1*sr):s+int(.25*sr)],f,sr)-lv for f,lv,s in pos}
for case in ('center','bass0','treble100','fuzz100'):
    print(case,'max |gain(sr)-gain(48k)| dB per level (freq<=4k / 8k):')
    for sr in (44100,96000,192000):
        d={lv:max(abs(res[(sr,case)][(f,lv)]-res[(48000,case)][(f,lv)]) for f in FR if f<=4000) for lv in LV}
        d8={lv:abs(res[(sr,case)][(8000,lv)]-res[(48000,case)][(8000,lv)]) for lv in LV}
        print('  ',sr,' '.join('%d:%.2f/%.2f'%(lv,d[lv],d8[lv]) for lv in LV))
