
import csv, importlib.util, subprocess, sys, os, json, random, math
from pathlib import Path
import numpy as np
HERE=Path('docs/gojira-measurements/v3/iterations').resolve()
def load(name, file):
    spec = importlib.util.spec_from_file_location(name, HERE/file); m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m); return m
fit2=load('fit2ref','06-modern-fit2-ref.py'); ref06=fit2.ref06; base=ref06.base
D=sys.argv[1]; W=Path(sys.argv[2]); W.mkdir(parents=True,exist_ok=True)
KN={'center':dict(fuzz=50,bass=0,treble=0),'bass0':dict(fuzz=50,bass=-12,treble=0),'bass100':dict(fuzz=50,bass=12,treble=0),'treble0':dict(fuzz=50,bass=0,treble=-12),'treble100':dict(fuzz=50,bass=0,treble=12),'fuzz75':dict(fuzz=75,bass=0,treble=0),'fuzz100':dict(fuzz=100,bass=0,treble=0),
 'fuzz0':dict(fuzz=0,bass=0,treble=0),'fuzz6.25':dict(fuzz=6.25,bass=0,treble=0),'fuzz12.5':dict(fuzz=12.5,bass=0,treble=0),'fuzz18.75':dict(fuzz=18.75,bass=0,treble=0),'fuzz25':dict(fuzz=25,bass=0,treble=0)}
x,segs=fit2.levels_probe(); src=W/'levels.wav'; base.write_wav_f32(src,x,x,48000)
R={}
for fn in ('06-modern-fit2-levels.csv','06-modern-fit3-levels-lowfuzz.csv'):
    for r in csv.DictReader(open(HERE/fn)): R[(r['case'],int(r['f']),int(r['level']))]=float(r['gain_db'])
KEYS=['EXP_TE','EXP_C0','EXP_C1','EXP_HPHZ','EXP_K','EXP_M','EXP_FZ0','EXP_FZ1','EXP_FZP']
def build(p):
    tag='_'.join('%.5g'%p[k] for k in KEYS); b=W/('bin_'+str(abs(hash(tag))))
    subprocess.run(['clang++','-std=c++20','-O2','-Isrc']+['-D%s=%.8g'%(k,p[k]) for k in KEYS]+['tests/buzzrig_fuzz_vintage_test.cpp','-o',str(b)],check=True)
    return b
def evaluate(p):
    b=build(p); tot=0;n=0;per={}
    for case,kn in KN.items():
        out=W/f'{case}.wav'; subprocess.run([str(b),'--render',str(src),str(out),'mode=1']+[f'{k}={v}' for k,v in kn.items()],check=True)
        y=base.read_wav(out)[1]; e=[]
        for (f,lv),s,nn in segs:
            seg=y[s+round(.1*48000):s+round(.2*48000)]; dc,amps=ref06.fit(seg,f)
            err=ref06.db(amps[0])-lv-R[(case,f,lv)]
            if -72<=lv<=-30 or case.startswith('fuzz') and float(case[4:])<=25: e.append(err)
        e=np.array(e); per[case]=float(np.sqrt(np.mean(e**2))); tot+=np.sum(e**2); n+=len(e)
    os.remove(b)
    return math.sqrt(tot/n),per
if __name__=='__main__':
    p=json.load(open(sys.argv[3]))
    lo=dict(EXP_TE=0.02,EXP_C0=0,EXP_C1=0,EXP_HPHZ=2000,EXP_K=-1,EXP_M=1.0,EXP_FZ0=0.0,EXP_FZ1=0.2,EXP_FZP=0.3)
    hi=dict(EXP_TE=0.4,EXP_C0=1.0,EXP_C1=2.0,EXP_HPHZ=12000,EXP_K=4,EXP_M=3.0,EXP_FZ0=0.12,EXP_FZ1=0.7,EXP_FZP=2.0)
    best,per=evaluate(p); print('start',best,{a:round(b,2) for a,b in per.items()},flush=True)
    random.seed(2)
    for it in range(int(sys.argv[4])):
        k=random.choice(KEYS); q=dict(p)
        q[k]=min(hi[k],max(lo[k],p[k]+random.gauss(0,0.12*(hi[k]-lo[k]))))
        v,per2=evaluate(q)
        if v<best: best,p,per=v,q,per2; print(it,'%.3f'%best,{a:round(b,4) for a,b in p.items()},{a:round(b,2) for a,b in per.items()},flush=True); json.dump(p,open(W/'best.json','w'))
