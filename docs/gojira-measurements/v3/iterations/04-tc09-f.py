# 04-tc09-f: independent pluck onsets on DI (HP840 envelope with hysteresis, no Thall input) vs Thall trigger td, all slots.
# Criterion (fixed before run): fixed-delay hypothesis holds if over slots with both an onset and td, (td - onset) has IQR <=1 ms and median in 9..13 ms.
import sys; sys.argv=['x','none','none']; sys.path.insert(0,'.')
import numpy as np
from scipy import signal
src=open('accept.py').read().split("def metrics")[0].replace("R, TAG = sys.argv[1], sys.argv[2]","R,TAG='none','none'")
ns={}; exec(compile(src,'acc','exec'),ns)
from common9 import *
from gtrace import gtrace
SER=ns['SERIES']; FS=48.
def smooth(a,t): p=np.exp(-1/(t*FS)); return signal.lfilter([1-p],[1,-p],a)
sos=signal.butter(2,840,'high',fs=SR,output='sos')
db=lambda v:20*np.log10(np.abs(v)+1e-12)
for ser in ('nat','low','di'):
    path,evs=SER[ser]; x=read_wav(path)[1][0]
    y0=thall(path,0,ser); y1=thall(path,100,ser)
    Ef=smooth(np.abs(signal.sosfilt(sos,x)),0.5)
    rows=[]; stats={'noTd':0,'startCut':0,'noOnset':0,'ok':0}
    for k,(n,s,e) in enumerate(evs):
        a0=max(0,s-96); b=min(s+3600,len(x))
        g,en=gtrace(y0[a0:b],y1[a0:b],hop=12,win=48)
        t=(np.arange(len(g))*12+24-(s-a0))/FS; ok=(t>=0)&~np.isnan(g)&(en>1e-9)
        td=None; why=''
        if not ok.any(): why='noTd'
        elif g[ok][0]<0.8: why='startCut'
        else:
            lo=np.where(ok&(g<0.5))[0]
            if len(lo): td=t[lo[0]]
            else: why='noTd'
        # independent onset: within slot [s-4ms, s+40ms], first sample where Ef>-62 dBFS and Ef>=9 dB over min of previous 8 ms (hysteresis: re-arm after 8 dB drop)
        w0=s-int(12*FS); seg=db(Ef[w0:s+int(40*FS)]); on=None  # scan starts at s-4 ms with 8 ms history
        for i in range(int(8*FS),len(seg)):
            if seg[i]>-62 and seg[i]-seg[i-int(8*FS):i].min()>=9: on=(i+w0-s)/FS; break
        if on is None: stats['noOnset']+=1
        if td is None: stats[why]+=1
        if td is not None and on is not None: stats['ok']+=1; rows.append((k,str(n)[:10],on,td,td-on))
    print('== %s: slots %d | %s'%(ser,len(evs),stats))
    if rows:
        d=np.array([r[4] for r in rows]); q=np.percentile(d,[10,25,50,75,90])
        print('   td-onset ms: N=%d  p10/25/50/75/90 = %s  IQR %.2f'%(len(d),np.round(q,2),q[3]-q[1]))
        if ser=='di':
            for r in rows: print('   slot %2d %-10s onset %6.2f td %6.2f diff %6.2f'%r)
