#!/usr/bin/env python3
"""14-freeze hold statistics: 9 cases used to choose the level-correction constant, 24 held out.
Usage (from the repository root): uv run --with numpy python3 14-freeze-heldout.py buzzrig_render new-work-directory
Also checks block-size independence, a 10 minute hold and the other reverb modes against nothing but the candidate.
"""
import sys,os,subprocess,wave,math,numpy as np
from concurrent.futures import ThreadPoolExecutor
EXE,S=sys.argv[1],os.path.abspath(sys.argv[2]); R=os.getcwd()
DI=R+'/docs/archive/v2/ab-verification/work/in/'
os.makedirs(S+'/sw',exist_ok=True)
def tone(name,freqs,sr=48000,anti=False,sec=1.0):
    p=f'{S}/sw/{name}.wav'
    t=np.arange(int(sr*sec))/sr
    v=sum(np.sin(2*np.pi*f*t) for f in freqs)*(10000/len(freqs))
    v=np.concatenate([v,np.zeros(sr)]).astype(np.int16)
    d=np.stack([v,-v if anti else v],1)
    with wave.open(p,'wb') as w: w.setparams((2,2,sr,0,'NONE','')); w.writeframes(d.astype(np.int16).tobytes())
    return p
base=dict(postFxSecOn=1,shimmerOn=1,shimmerMix=100,shimmerDuck=0,shimmerDamping=6500,shimmerDecay=15,shimmerPitch=4,stereoIn=1)
def dur(p): return float(subprocess.check_output(['ffprobe','-v','error','-show_entries','format=duration','-of','default=nw=1:nk=1',p]))
def case(name,src,auto='shimmerFreeze=0:0:1,1.2:1:1',start=2,sr=48000,block=64,**kw): return (name,src,auto,start,sr,block,dict(base,**kw))
def fit():
    s=tone('a1',[55]); c=[case(f'int{i}',s,shimmerPitch=i) for i in (0,1,4,5)]
    c+=[case('anti44',tone('anti44',[55],44100,True),sr=44100,block=512,shimmerPitch=5),case('anti96',tone('anti96',[55],96000,True),sr=96000,block=1024,shimmerPitch=5),
        case('recap',s,'shimmerFreeze=0:0:1,1.2:1:1,4:0:1,5:1:1',6,shimmerDecay=4.5)]
    for n in ('DI_A01','DI_B01'):
        k=max(1,int(dur(DI+n+'.wav'))-1); c.append(case(n,DI+n+'.wav',f'shimmerFreeze=0:0:1,{k}:1:1',k+1,block=512))
    return c
def heldout():
    c=[]
    for n,f in (('e1',[41.2]),('b1',[61.74]),('e2',[82.41]),('fifth',[55,82.41]),('chord',[110,138.59,164.81]),('a4',[440]),('hi',[1760])):
        s=tone(n,f); c.append(case(n,s)); c.append(case(n+'-recap',s,'shimmerFreeze=0:0:1,0.8:1:1,3:0:1,3.7:1:1',5,shimmerDecay=4.5))
    for n in ('DI_A02','DI_A03','DI_A04','DI_A06','DI_B02'):
        for k in (4,9):
            c.append(case(f'{n}@{k}',DI+n+'.wav',f'shimmerFreeze=0:0:1,{k}.3:1:1',k+1,block=512,shimmerDecay=15 if k==4 else 4.5,shimmerPitch=4 if k==4 else 3))
    return c
def run(c,exe,env,tag):
    name,src,auto,start,sr,block,kw=c; out=f'{S}/sw/{tag}-{name}.wav'
    tail=max(0,start+62-dur(src))
    cmd=[exe,'--all-off','--in',src,'--out',out,'--block',str(block),'--tail-sec',f'{tail:.2f}','--automate-env',auto]
    for k,v in kw.items(): cmd+=['--set',f'{k}={v}']
    subprocess.run(cmd,check=True,capture_output=True,env=dict(os.environ,**env))
    x=np.frombuffer(subprocess.check_output(['ffmpeg','-v','error','-i',out,'-f','f32le','-']),'f4').reshape(-1,2).astype(float)
    os.remove(out)
    w=[x[(start+i)*sr:(start+i+1)*sr] for i in range(61)]
    r=np.array([10*np.log10(np.mean(a*a)+1e-30) for a in w]); p=np.array([20*np.log10(np.abs(a).max()+1e-15) for a in w])
    assert np.isfinite(x).all() and len(w[-1])==sr
    return dict(name=name,first=r[0],drift=r[-1]-r[0],span=r.max()-r.min(),slope=np.polyfit(np.arange(61),r,1)[0]*60,pk=p.max()-p[0],pkslope=np.polyfit(np.arange(61),p,1)[0]*60,abs=p.max())
def suite(cases,exe,env={},tag='x'):
    with ThreadPoolExecutor(6) as ex: return list(ex.map(lambda c:run(c,exe,env,tag),cases))
def summary(rs,label):
    q=[r for r in rs if r['first']>-90]
    f=lambda k:max(abs(r[k]) for r in q)
    print(f"{label:28s} n={len(q)}/{len(rs)} |drift| {f('drift'):.3f}  span max {f('span'):.3f} mean {np.mean([r['span'] for r in q]):.3f}  |rms slope/60s| {f('slope'):.3f}  pk growth {max(r['pk'] for r in q):.3f} pkslope {f('pkslope'):.3f} absPk {max(r['abs'] for r in q):.2f}",flush=True)
summary(suite(fit(),EXE,tag='fit'),'fit (selection)')
rs=suite(heldout(),EXE,tag='held'); summary(rs,'held out')
for r in rs: print(f"  {r['name']:14s} first {r['first']:9.3f} drift {r['drift']:+.3f} span {r['span']:.3f} peak growth {r['pk']:+.3f}")
assert all(abs(r['drift'])<=1 for r in rs if r['first']>-90)

def render(src,sets,auto,block,tail):
    out=S+'/sw/x.wav'
    cmd=[EXE,'--all-off','--in',src,'--out',out,'--block',str(block),'--tail-sec',str(tail),'--alloc-check']
    for k,v in sets.items(): cmd+=['--set',f'{k}={v}']
    for a in auto: cmd+=['--automate-env',a]
    p=subprocess.run(cmd,check=True,capture_output=True,text=True); assert 'alloc_check_new_calls\t0' in p.stdout+p.stderr
    return np.frombuffer(subprocess.check_output(['ffmpeg','-v','error','-i',out,'-f','f32le','-']),'f4').reshape(-1,2).astype(float)
a1=tone('a1',[55])
g=lambda n:n*1024/48000-0.00001   # half a sample early: event lands on the same block boundary at 64/512/1024
auto=(f'shimmerFreeze=0:0:1,{g(56):.9f}:1:1,{g(190):.9f}:0:1,{g(240):.9f}:1:1',)
ref=render(a1,base,auto,1024,8)
for b in (64,512):
    d=np.abs(render(a1,base,auto,b,8)-ref).max(); print('block',b,'vs 1024 max diff FS',d); assert d<1e-6
x=render(a1,base,('shimmerFreeze=0:0:1,1.2:1:1',),64,600)
r=[10*np.log10(np.mean(x[t*48000:(t+10)*48000]**2)) for t in range(3,593,10)]
print(f'10 min hold: 10 s windows first {r[0]:.3f} last {r[-1]:.3f} span {max(r)-min(r):.3f} dB, peak {20*np.log10(np.abs(x[96000:]).max()):.2f} dBFS')
assert abs(r[-1]-r[0])<=1 and np.isfinite(x).all()
