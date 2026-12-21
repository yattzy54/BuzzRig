# 04-tc09-f-grid: where is the true pluck relative to the markup slot start on di (all 81 slots)? Wide scan s-30..s+40 ms, same onset rule as 04-tc09-f.py.
import sys; sys.argv=['x','none','none']; sys.path.insert(0,'.')
import numpy as np
from scipy import signal
src=open('accept.py').read().split("def metrics")[0].replace("R, TAG = sys.argv[1], sys.argv[2]","R,TAG='none','none'")
ns={}; exec(compile(src,'acc','exec'),ns)
from common9 import *
SER=ns['SERIES']; FS=48.
def smooth(a,t): p=np.exp(-1/(t*FS)); return signal.lfilter([1-p],[1,-p],a)
sos=signal.butter(2,840,'high',fs=SR,output='sos'); db=lambda v:20*np.log10(np.abs(v)+1e-12)
path,evs=SER['di']; x=read_wav(path)[1][0]; Ef=smooth(np.abs(signal.sosfilt(sos,x)),0.5)
H=int(8*FS); res=[]
for k,(n,s,e) in enumerate(evs):
    w0=s-int(38*FS); seg=db(Ef[w0:s+int(40*FS)]); on=None
    for i in range(H,len(seg)):
        if seg[i]>-62 and seg[i]-seg[i-H:i].min()>=9: on=(i+w0-s)/FS; break
    res.append(on)
r=np.array([np.nan if v is None else v for v in res])
print('di slots',len(r),'with onset in s-30..s+40:',int((~np.isnan(r)).sum()))
print('onset rel. slot start ms: p10/25/50/75/90 =',np.round(np.nanpercentile(r,[10,25,50,75,90]),2))
print('hist (ms bins):',np.histogram(r[~np.isnan(r)],bins=[-31,-20,-10,-5,-2,0,2,5,10,20,41])[0])
