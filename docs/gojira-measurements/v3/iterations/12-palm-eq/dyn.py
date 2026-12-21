import sys, subprocess, os, numpy as np
from common import *
from evalpalm import band
BIN='bin/test'
def seg(src,tag,extra):
    os.makedirs(tag,exist_ok=True); subprocess.run([BIN,'--process',f'{src}/DYN.wav',f'{tag}/DYN.wav']+extra,check=True)
    ref=ld(f'{src}/DYN.wav'); y=ld(f'{tag}/DYN.wav'); rb,yb=band(ref),band(y)
    res={}
    for nm,(a,b) in {'chord 7-10s':(7,10),'chord 7-8s':(7,8),'palm mutes 10-12s':(10,12)}.items():
        A,B=int(a*sr),int(b*sr)
        res[nm]=20*np.log10(np.sqrt(np.mean(yb[A:B]**2))/np.sqrt(np.mean(rb[A:B]**2)))
    return res
if __name__=='__main__':
    for src in ['dyn0','dynm12']:
        print(src, {k:round(v,2) for k,v in seg(src,'c_'+src,sys.argv[1:]).items()})
