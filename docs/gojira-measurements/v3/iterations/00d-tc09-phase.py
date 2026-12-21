# 00d-tc09: amplitude and phase of Chug 25/50/75/100 vs Chug 0 on steady sines (incl. 226 Hz crossover), Thall vs BuzzRig, -36 dBFS (below the trigger).
import sys; R=sys.argv[1]; sys.argv=['x','none','none']; sys.path.insert(0,'.')
import numpy as np
from common9 import *
F=(41.2,55,82.4,110,164.8,226,330,452,800,1600); L=3.0
x=np.concatenate([np.concatenate([np.zeros(SR//4),10**(-36/20)*np.sin(2*np.pi*f*np.arange(int(L*SR))/SR)]) for f in F])
p=WORK/'tc09ph_in.wav'; write_wav(p,x)
def lock(y,f,a,b):
    t=np.arange(a,b)/SR; z=y[a:b]*np.exp(-2j*np.pi*f*t); return 2*np.mean(z)
def run(y):
    o=[]; pos=0
    for f in F:
        a=pos+SR//4+SR; b=pos+SR//4+int(L*SR)-SR//10; o.append(lock(y,f,a,b)); pos+=SR//4+int(L*SR)
    return np.array(o)
T={c:run(thall(p,c,'tc09ph')) for c in (0,25,50,75,100)}
B={c:run(buzz(R,p,c,'tc09ph_h')) for c in (0,25,50,75,100)}
print('hz | chug | thall dB / deg | buzz dB / deg | d dB / d deg')
mx=0; mp=0
for c in (25,50,75,100):
    for i,f in enumerate(F):
        tg=20*np.log10(abs(T[c][i]/T[0][i])); tp=np.degrees(np.angle(T[c][i]/T[0][i]))
        bg=20*np.log10(abs(B[c][i]/B[0][i])); bp=np.degrees(np.angle(B[c][i]/B[0][i]))
        dp=(bp-tp+180)%360-180; mx=max(mx,abs(bg-tg)); mp=max(mp,abs(dp))
        if c==100 or f==226: print('%6.1f %3d | %6.2f %7.1f | %6.2f %7.1f | %5.2f %6.1f'%(f,c,tg,tp,bg,bp,bg-tg,dp))
print('max |d dB| %.2f  max |d phase| %.1f deg'%(mx,mp))
