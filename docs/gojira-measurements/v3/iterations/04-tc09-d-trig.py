import sys; sys.argv=['x','none','none']; sys.path.insert(0,'.')
import numpy as np, itertools
from scipy import signal
src=open('accept.py').read().split("def metrics")[0].replace("R, TAG = sys.argv[1], sys.argv[2]","R,TAG='none','none'")
ns={}; exec(compile(src,'acc','exec'),ns)
from common9 import *
from gtrace import gtrace
SER=ns['SERIES']; W=int(60*48)
def hpf(x,fc): return x if fc is None else signal.sosfilt(signal.butter(2,fc,'high',fs=SR,output='sos'),x)
def smooth(a,tau_ms):
    p=np.exp(-1/(tau_ms*48.)); return signal.lfilter([1-p],[1,-p],a)
# observed Thall trigger times
OBS={}; X={}
for ser in ('nat','low','tempo','di'):
    path,evs=SER[ser]; x=read_wav(path)[1][0]; X[ser]=x
    y0=thall(path,0,ser); y1=thall(path,100,ser); o=[]
    for n,s,e in evs:
        a0=max(0,s-96); b=min(s+3600,len(x))
        g,en=gtrace(y0[a0:b],y1[a0:b],hop=12,win=48)
        t=(np.arange(len(g))*12+24-(s-a0))/48.; ok=(t>=0)&~np.isnan(g)&(en>1e-9)
        if not ok.any() or g[ok][0]<0.8: continue
        lo=np.where(ok&(g<0.5))[0]
        if len(lo): o.append((n,s,t[lo[0]]))
    OBS[ser]=o; print(ser,'usable events with Thall trigger:',len(o),'of',len(evs))
def cross(a,s,T):
    c=np.where(a[s:s+W]>T)[0]; return c[0]/48. if len(c) else 99.
best=None; rows=[]
for fc,tau in itertools.product((None,226,840,2000),(0.25,0.5,1,2,3,5,8)):
    E={k:smooth(np.abs(hpf(X[k],fc)),tau) for k in X}
    for Tdb in np.arange(-95,-35,1.0):
        T=10**(Tdb/20)
        err=lambda ser:np.array([min(cross(E[ser],s,T),60)-td for n,s,td in OBS[ser]])
        en=err('nat'); loss=np.mean(np.abs(en))
        rows.append((loss,fc,tau,Tdb))
rows.sort(key=lambda r:r[0])
print('top fits on nat only (mean |err| ms): '); 
for r in rows[:6]: print('  hp',r[1],'tau',r[2],'T %.0f dBFS'%r[3],'loss %.2f'%r[0])
# held-out
def report(fc,tau,Tdb):
    T=10**(Tdb/20); out={}
    for ser in ('low','tempo','di'):
        E=smooth(np.abs(hpf(X[ser],fc)),tau)
        e=np.array([min(cross(E,s,T),60)-td for n,s,td in OBS[ser]]); out[ser]=e
        if not len(e): continue
        print('   ',ser.ljust(6),'N=%2d'%len(e),'median|err| %.2f ms  p90|err| %.2f ms  bias %.2f'%(np.median(abs(e)),np.percentile(abs(e),90),np.median(e)))
    return out
for r in rows[:3]:
    print('held-out for hp',r[1],'tau',r[2],'T',r[3]); report(r[1],r[2],r[3])
# shipped-detector port baseline on the same events: strength>0.5 crossing
exec(open('../../gojira-measurements/v3/iterations/04-tc09-c-det.py').read().split("x=read_wav")[0].split("from common9 import *")[1])
print('shipped detector port (r*g>0.5), nat + held-out:')
for ser in ('nat','low','tempo','di'):
    r_,g_,ab=det(X[ser]); st=r_*g_
    e=np.array([min(cross(st,s,0.5),60)-td for n,s,td in OBS[ser]])
    if not len(e): continue
    print('   ',ser.ljust(6),'N=%2d'%len(e),'median|err| %.2f ms  p90|err| %.2f ms  bias %.2f'%(np.median(abs(e)),np.percentile(abs(e),90),np.median(e)))
print('--- combined: shipped ratio gate r (hp840 fast/slow) AND new level gate hp226 tau2 > T (T fitted on nat only: -60)')
for Tdb in (-60,-64,-70):
  for ser in ('nat','low','di'):
    r_,g_,ab=det(X[ser]); E=smooth(np.abs(hpf(X[ser],226)),2); st=r_*(E>10**(Tdb/20))
    e=np.array([min(cross(st,s,0.5),60)-td for n,s,td in OBS[ser]])
    print('  T',Tdb,ser.ljust(5),'N=%2d'%len(e),'median|err| %.2f ms  p90|err| %.2f ms  bias %.2f  missed(>=60ms) %d'%(np.median(abs(e)),np.percentile(abs(e),90),np.median(e),(e+np.array([td for n,s,td in OBS[ser]])>=60).sum()))
