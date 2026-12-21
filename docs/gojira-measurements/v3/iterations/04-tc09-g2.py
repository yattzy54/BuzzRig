# 04-tc09-g2 (second grid, declared after run 1 showed td~0 for impulsive plucks): vary the band limit fmax of the pluck harmonics.
# Criterion 2 (fixed before this run): level trigger on HP226 predicts td grows monotonically as fmax drops: median td(5k) < td(1.2k) < td(0.5k) at each level/f0; otherwise level-on-HP226 is not the sole cue.
# (original 04-tc09-g header follows)
# 04-tc09-g: Thall trigger delay on synthetic single plucks with a KNOWN zero (first nonzero sample).
# Criterion (fixed before the run): "fixed launch delay" holds if for every level x f0 x attack condition
# td (first G<0.5 after zero, G from gtrace of Thall c=0 vs c=100) has IQR <=1 ms over its 8 plucks,
# and medians of the 4 conditions at one attack differ by <=1 ms. Otherwise the delay depends on level/pitch/attack.
import sys; sys.argv=['x','none','none']; sys.path.insert(0,'.')
import numpy as np
from common9 import *
from gtrace import gtrace
FS=48.; rng=np.random.default_rng(9)
FM=(5000,1200,500)
conds=[(lv,f0,fm) for fm in FM for lv in (-18,-30) for f0 in (55,110)]
x=np.zeros(int(0.5*SR)); ev=[]
for ci,(lv,f0,fm) in enumerate(conds):
    at=2.0
    for r in range(8):
        n=int(0.6*SR); t=np.arange(n)/SR
        env=np.minimum(1,t/(at*1e-3))*np.exp(-t/0.20)
        raw=env*sum(np.sin(2*np.pi*f0*k*t+.37*k)*np.exp(-t*k/.12)/k for k in range(1,max(2,int(fm/f0)+1)))
        raw*=10**(lv/20)/np.abs(raw).max()
        pad=int(0.9*SR)+int(rng.integers(0,48))
        x=np.concatenate([x,np.zeros(pad),raw]); ev.append((ci,len(x)-n)) 
x=np.concatenate([x,np.zeros(SR)])
p=WORK/'tc09g2_in.wav'; write_wav(p,x)
y0=thall(p,0,'tc09g2'); y1=thall(p,100,'tc09g2')
print('SR',SR,'plucks',len(ev),'input max',np.abs(x).max())
res={}
for ci,s in ev:
    a0=s-960; b=s+4800
    g,en=gtrace(y0[a0:b],y1[a0:b],hop=12,win=48)
    t=(np.arange(len(g))*12+24-960)/FS; ok=(t>=0)&~np.isnan(g)&(en>1e-12)
    lo=np.where(ok&(g<0.5))[0]; td=t[lo[0]] if len(lo) else np.nan
    res.setdefault(ci,[]).append(td)
rows={}
for ci,(lv,f0,fm) in enumerate(conds):
    d=np.array(res[ci]); q=np.nanpercentile(d,[25,50,75]); rows[(lv,f0,fm)]=q[1]
    print('lvl %d f0 %d fmax %d: N=%d noTd=%d td p25/50/75 = %s IQR %.2f | all %s'%(lv,f0,fm,len(d),np.isnan(d).sum(),np.round(q,2),q[2]-q[0],np.round(d,1)))
mono=all(rows[(lv,f0,5000)]<rows[(lv,f0,1200)]<rows[(lv,f0,500)] for lv in (-18,-30) for f0 in (55,110))
print('td monotonic in fmax drop (all 4 lvl/f0):',mono)
