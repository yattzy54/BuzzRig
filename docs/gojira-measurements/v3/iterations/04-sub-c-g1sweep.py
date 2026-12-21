"""04-sub-c: Sub Mix attack/sustain change on tc05_low vs sub cutoff (100/125/150 Hz) and vs mix.
Usage (repo root): python3 04-sub-c-g1sweep.py SCRATCH_DIR
SCRATCH_DIR holds b/buzzrig_render (125 Hz, current), render_c100 and render_c150 (same sources with the
ChugSubVoice::prepare default cutoff edited temporarily) and run/ for output. Same onset detector and G1 as 04-sub-c.py."""
import subprocess,sys,numpy as np
from scipy.io import wavfile
SR=48000
src='docs/archive/thall-chug-tc05/inputs/tc05_chug_in.wav'
S=sys.argv[1].rstrip('/')+'/'
def rd(p):
    sr,x=wavfile.read(p); x=x.astype(float)
    if x.dtype!=float: pass
    return x if x.ndim==1 else x[:,0]
def sm(x,ms):
    n=int(SR*ms/1000); return np.sqrt(np.convolve(x*x,np.ones(n)/n,mode='same'))
sr,x=wavfile.read(src); x=x.astype(float)/2**31
e5=sm(x,5); back=int(.08*SR); cand=np.where((e5[back:]>3*e5[:-back]+1e-9)&(e5[back:]>10**(-45/20)))[0]+back
ons=[];last=-10**9
for i in cand:
    if i-last>int(.15*SR): ons.append(i); last=i
def ar(y,o):
    a=np.abs(y[o:o+int(.03*SR)]).max(); s=np.sqrt(np.mean(y[o+int(.1*SR):o+int(.4*SR)]**2))+1e-12
    return 20*np.log10(a/s)
def render(bin,tag,sub):
    d=S+f'run/g1_{tag}_{sub}.wav'
    subprocess.run([bin,'--in',src,'--out',d,'--all-off','--block','512','--quiet','--set','chugAdv_engine=1','--set','chugAdv_chug=50','--set',f'chugAdv_sub_mix={sub}'],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    return rd(d)
for tag,bin in (('125',S+'b/buzzrig_render'),('100',S+'render_c100'),('150',S+'render_c150')):
    y0=render(bin,tag,0); y1=render(bin,tag,100)
    d=np.array([ar(y1,o+116)-ar(y0,o+116) for o in ons])
    low=lambda y: 20*np.log10(np.sqrt(np.mean(y**2)))
    print(f'cutoff {tag} Hz: onsets {len(ons)} G1 Sub100 median {np.median(d):+.2f} dB p10 {np.percentile(d,10):+.2f} worst {d.min():+.2f} | RMS growth {low(y1)-low(y0):+.2f} dB')
print('--- mix sweep, 125 Hz, tc05_low')
y0=render(S+'b/buzzrig_render','125',0)
for m in (25,50,70,85,100):
    y=render(S+'b/buzzrig_render','125',m)
    d=np.array([ar(y,o+116)-ar(y0,o+116) for o in ons])
    print(f'Sub {m:3d}%: G1 median {np.median(d):+.2f} dB p10 {np.percentile(d,10):+.2f}')
