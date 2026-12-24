# Model for 11-slot-click.md: run with numpy and scipy, no arguments.
# the same IR put in again under 197 Hz, IR as in writeIr() of the level law test; no other filters
import numpy as np
from scipy.signal import fftconvolve, butter, sosfiltfilt
sr=48000;F=2400
def ir(seed,L=2880):
    r=np.random.default_rng(seed);c=1-np.exp(-2*np.pi*4000/sr);x=low=0;h=np.zeros(L)
    for i in range(L):
        t=i/sr;x+=c*((20 if i==0 else 0)+r.uniform(-1,1)*np.exp(-t/.004)-x);low+=c*(x-low)
        h[i]=.25*(np.exp(-t/.01)*np.sin(2*np.pi*110*t)+1.5*np.exp(-t/.002)*np.sin(2*np.pi*(800+200*seed)*t))+.5*low
    return h
n=np.arange(60000);T=30000
hp=butter(6,2000/(sr/2),'high',output='sos')
res={}
for seed in range(1,9):
  h=ir(seed)
  for ph in np.linspace(0,np.pi,12,endpoint=False):
    x=.2*np.sin(2*np.pi*197*n/sr+ph); C=lambda v:fftconvolve(v,h)[:len(n)]
    g=np.clip(1-(n-T+1)/F,0,1); y=C(x)
    out={'base':C(x*(n>=T))*(1-g)+y*g,'fix':C(x*(1-g))+y*g,'both at input':C(x*(1-g))+C(x*g)}
    st=np.abs(np.diff(y[20000:29000])).max(); pk=np.abs(y[20000:29000]).max()
    for k,v in out.items():
        hf=np.abs(sosfiltfilt(hp,v)[T-500:T+8000]).max()/pk
        res.setdefault(k,[]).append((np.abs(np.diff(v[T-100:T+8000])).max()/st,20*np.log10(hf+1e-15),np.abs(v[T:T+8000]).max()/pk))
for k,v in res.items(): v=np.array(v); print(k,'worst step %.3f, above 2 kHz %.1f dB, peak x%.3f'%tuple(v.max(0)))
