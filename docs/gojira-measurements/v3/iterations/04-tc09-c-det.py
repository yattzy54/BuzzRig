import sys; sys.path.insert(0,'.')
import numpy as np
from common9 import *
sr=48000.
def op(g): g=np.tan(np.pi*g/sr); return g/(1+g)
G=op(837.4)
def lp1(x,G):
    s=0.;y=np.empty_like(x)
    for i,v in enumerate(x):
        d=(v-s)*G; o=d+s; s=o+d; y[i]=o
    return y
def tc(s): return 1-np.exp(-1/(s*sr))
fr,sa,sl=tc(.003785),tc(.003501),tc(.018962)
def det(x):
    h1=x-lp1(x,G); h2=h1-lp1(h1,G); a=np.abs(h2)
    ef=np.zeros_like(a);es=np.zeros_like(a);f=s=0.
    for i,v in enumerate(a):
        f=v if v>f else f+fr*(v-f); s+=(sa if v>s else sl)*(v-s); ef[i]=f;es[i]=s
    r=np.clip((20*np.log10((ef+3.858e-5)/(es+3.858e-5))-9.2705)/5.6669,0,1)
    ab=20*np.log10(ef+1e-12); g=np.clip((ab-(-63.607))/9.8171,0,1)
    return r,g,ab
x=read_wav(NAT)[1][0]
r,g,ab=det(x)
for n,s,e in nat_events():
    w=slice(max(0,s-48),s+960)
    print(n.ljust(10),'max r %.2f  max g %.2f  max strength %.2f  peak absDb %.1f'%(r[w].max(),g[w].max(),(r*g)[w].max(),ab[w].max()))
print('--- time (ms after slot start) of first strength>0.5, and of first |x|>0.002; envelope of sub band')
st=r*g
for n,s,e in nat_events():
    w=st[s:s+4800]; t=np.argmax(w>0.5) if (w>0.5).any() else -1
    a=np.abs(x[s:s+4800]); t0=np.argmax(a>0.003)
    print(n.ljust(10),'trig %.1f ms'%(t/48 if t>=0 else -1),' first |x|>.003: %.1f ms'%(t0/48))
