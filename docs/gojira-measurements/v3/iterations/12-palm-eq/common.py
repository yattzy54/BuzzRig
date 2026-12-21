import numpy as np, scipy.signal as sg
from scipy.io import wavfile
sr=48000
DI='/Users/mamontov/Nextcloud/BuzzOuter/ReaperProjects/Pitch/docs/archive/v2/ab-verification/work/in/DI_%s.wav'
def ld(p):
    s,x=wavfile.read(p); return x[:,0].astype(np.float64)
def bp(x,fc,q):
    w=fc/sr*2*np.pi; al=np.sin(w)/(2*q)
    return sg.lfilter([al,0,-al],[1+al,-2*np.cos(w),1-al],x)
def events(name):
    x=ld(DI%name); k=240; n=len(x)//k
    e=np.sqrt(np.mean(x[:n*k].reshape(n,k)**2,axis=1)+1e-20); d=20*np.log10(e+1e-9)
    ons=[]; i=4; last=-100
    while i<len(d)-120:
        if d[i]>-45 and d[i]-d[i-4]>9 and i-last>20:
            pk=i+int(np.argmax(d[i:i+8])); p=d[pk]; t15=1000
            for j in range(pk+1,min(pk+200,len(d))):
                if d[j]<p-15: t15=(j-pk)*5; break
            ons.append((pk*k,p,t15)); last=pk; i=pk+10
        else: i+=1
    return ons
