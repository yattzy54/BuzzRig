# 04-tc09-e: level gate (HP226) + onset (fast/slow envelope ratio) vs observed Thall trigger. Fit on nat only; held-out low, di.
import sys; sys.argv=['x','none','none']; sys.path.insert(0,'.')
import numpy as np, itertools
from scipy import signal
src=open('accept.py').read().split("def metrics")[0].replace("R, TAG = sys.argv[1], sys.argv[2]","R,TAG='none','none'")
ns={}; exec(compile(src,'acc','exec'),ns)
from common9 import *
from gtrace import gtrace
SER=ns['SERIES']; W=int(60*48)
def smooth(a,tau_ms):
    p=np.exp(-1/(tau_ms*48.)); return signal.lfilter([1-p],[1,-p],a)
sos=signal.butter(2,226,'high',fs=SR,output='sos')
OBS={}; X={}
for ser in ('nat','low','di'):
    path,evs=SER[ser]; x=read_wav(path)[1][0]; X[ser]=x
    y0=thall(path,0,ser); y1=thall(path,100,ser); o=[]
    for n,s,e in evs:
        a0=max(0,s-96); b=min(s+3600,len(x))
        g,en=gtrace(y0[a0:b],y1[a0:b],hop=12,win=48)
        t=(np.arange(len(g))*12+24-(s-a0))/48.; ok=(t>=0)&~np.isnan(g)&(en>1e-9)
        if not ok.any() or g[ok][0]<0.8: continue
        lo=np.where(ok&(g<0.5))[0]
        if len(lo): o.append((n,s,t[lo[0]]))
    OBS[ser]=o; print(ser,'usable',len(o),'of',len(evs))
A={k:np.abs(signal.sosfilt(sos,X[k])) for k in X}
def cross(a,s):
    c=np.where(a[s:s+W])[0]; return c[0]/48. if len(c) else 99.
def errs(ser,F):
    return np.array([min(cross(F,s),60)-td for n,s,td in OBS[ser]])
rows=[]
for tf,ts in itertools.product((0.25,0.5,1,2),(4,8,16,32)):
    if ts<=tf*2: continue
    # wait: env at slot start belongs to previous note -> onset = fast above R*slow
    Ef={k:smooth(A[k],tf) for k in A}; Es={k:smooth(A[k],ts) for k in A}
    for Rdb in (0,3,6,9,12):
      R=10**(Rdb/20)
      for Tdb in range(-85,-45,3):
        T=10**(Tdb/20)
        F=(Ef['nat']>T)&(Ef['nat']>R*Es['nat'])
        e=errs('nat',F); rows.append((np.mean(np.abs(e)),tf,ts,Rdb,Tdb))
rows.sort(key=lambda r:r[0])
print('top on nat:'); [print('  tf %.2f ts %d R %d dB T %d  loss %.2f'%(r[1],r[2],r[3],r[4],r[0])) for r in rows[:6]]
def rep(r):
    _,tf,ts,Rdb,Tdb=r; R=10**(Rdb/20); T=10**(Tdb/20); res={}
    for ser in ('nat','low','di'):
        Ef=smooth(A[ser],tf); Es=smooth(A[ser],ts); F=(Ef>T)&(Ef>R*Es); e=errs(ser,F); res[ser]=e
        miss=int(sum(1 for (n,s,td),v in zip(OBS[ser],e) if v+td>=60))
        print('   %-4s N=%2d median|err| %.2f p90|err| %.2f bias %.2f missed %d'%(ser,len(e),np.median(abs(e)),np.percentile(abs(e),90),np.median(e),miss))
for r in rows[:3]:
    print('cand tf %.2f ts %d R %d T %d'%r[1:]); rep(r)
