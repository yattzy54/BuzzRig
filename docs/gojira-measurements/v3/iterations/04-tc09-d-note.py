import sys; sys.path.insert(0,'.')
import numpy as np
from scipy import signal
from common9 import *
from gtrace import gtrace
x=read_wav(NAT)[1][0]
y0=thall(NAT,0,'nat'); y1=thall(NAT,100,'nat')
def sos(kind,fc): return signal.butter(2,fc,kind,fs=SR,output='sos')
F={'bb':x,'lp226':signal.sosfilt(sos('low',226),x),'hp226':signal.sosfilt(sos('high',226),x),
   'hp840':signal.sosfilt(sos('high',840),x),'hp2k':signal.sosfilt(sos('high',2000),x)}
def env(a,rel_ms=20):
    r=np.exp(-1/(rel_ms*48.)); y=np.empty_like(a); e=0.
    for i,v in enumerate(np.abs(a)):
        e=v if v>e else e*r; y[i]=e
    return y
E={k:env(v) for k,v in F.items()}
db=lambda v:20*np.log10(v+1e-12)
rows=[]
print('note      td_ms  '+'  '.join(f'{k:>6}' for k in E)+'   (peak-env dBFS at td)   | G first<0.5, G recovered>0.5 (ms)')
for n,s,e in nat_events():
    a0=max(0,s-96); g,en=gtrace(y0[a0:s+14400],y1[a0:s+14400],hop=12,win=48)
    t=(np.arange(len(g))*12+24-(s-a0))/48.
    ok=(t>=0)&~np.isnan(g)
    lo=np.where(ok&(g<0.5))[0]; td=t[lo[0]] if len(lo) else np.nan
    rec=np.where(ok&(t>td)&(g>0.5))[0]; tr=t[rec[0]] if len(rec) else np.nan
    i=s+int(max(td,0)*48)
    print(n.ljust(10),'%5.2f '%td,' '.join('%7.1f'%db(E[k][i]) for k in E),'  | %5.1f'%tr)
    rows.append((n,td,[db(E[k][i]) for k in E]))
q=[r for r in rows if r[0].endswith('_30')]
print('spread over -30 notes (max-min dB):',' '.join(f'{k}={np.ptp([r[2][j] for r in q]):.1f}' for j,k in enumerate(E)))
