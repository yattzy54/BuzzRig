# 04-tc09-g: Thall trigger delay on synthetic single plucks with a KNOWN zero (first nonzero sample).
# Criterion (fixed before the run): "fixed launch delay" holds if for every level x f0 x attack condition
# td (first G<0.5 after zero, G from gtrace of Thall c=0 vs c=100) has IQR <=1 ms over its 8 plucks,
# and medians of the 4 conditions at one attack differ by <=1 ms. Otherwise the delay depends on level/pitch/attack.
import sys; sys.argv=['x','none','none']; sys.path.insert(0,'.')
import numpy as np
from common9 import *
from gtrace import gtrace
FS=48.; rng=np.random.default_rng(9)
conds=[(lv,f0,at) for at in (0.5,2.0) for lv in (-18,-30) for f0 in (55,110)]
x=np.zeros(int(0.5*SR)); ev=[]
for ci,(lv,f0,at) in enumerate(conds):
    for r in range(8):
        n=int(0.6*SR); t=np.arange(n)/SR
        env=np.minimum(1,t/(at*1e-3))*np.exp(-t/0.20)
        raw=env*sum(np.sin(2*np.pi*f0*k*t+.37*k)*np.exp(-t*k/.12)/k for k in range(1,max(2,int(5000/f0))))
        raw*=10**(lv/20)/np.abs(raw).max()
        pad=int(0.9*SR)+int(rng.integers(0,48))
        x=np.concatenate([x,np.zeros(pad),raw]); ev.append((ci,len(x)-n)) 
x=np.concatenate([x,np.zeros(SR)])
p=WORK/'tc09g_in.wav'; write_wav(p,x)
y0=thall(p,0,'tc09g'); y1=thall(p,100,'tc09g')
print('SR',SR,'plucks',len(ev),'input max',np.abs(x).max())
res={}
for ci,s in ev:
    a0=s-960; b=s+4800
    g,en=gtrace(y0[a0:b],y1[a0:b],hop=12,win=48)
    t=(np.arange(len(g))*12+24-960)/FS; ok=(t>=0)&~np.isnan(g)&(en>1e-12)
    lo=np.where(ok&(g<0.5))[0]; td=t[lo[0]] if len(lo) else np.nan
    res.setdefault(ci,[]).append(td)
rows=[]
for ci,(lv,f0,at) in enumerate(conds):
    d=np.array(res[ci]); q=np.nanpercentile(d,[25,50,75]) if np.isfinite(d).any() else [np.nan]*3
    rows.append(q[1]); print('lvl %d f0 %d attack %.1f ms: N=%d noTd=%d td p25/50/75 = %s IQR %.2f | all %s'%(lv,f0,at,len(d),np.isnan(d).sum(),np.round(q,2),q[2]-q[0],np.round(d,1)))
iqr_ok=all((np.nanpercentile(res[c],75)-np.nanpercentile(res[c],25))<=1 for c in res if np.isfinite(res[c]).any())
for ai,at in enumerate((0.5,2.0)):
    m=rows[ai*4:ai*4+4]; print('attack %.1f: median spread %.2f ms'%(at,np.nanmax(m)-np.nanmin(m)))
print('IQR<=1 all conditions:',iqr_ok)
