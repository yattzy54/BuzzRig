import sys, subprocess, numpy as np
from common import *
BIN='bin/test'
def band(x,lo=100,hi=200):
    X=np.fft.rfft(x); f=np.fft.rfftfreq(len(x),1/sr); X[(f<lo)|(f>hi)]=0; return np.fft.irfft(X,len(x))
def run(tag, src, extra, names):
    out={}
    for nm in names:
        o=f'{tag}/{nm}.wav'; import os; os.makedirs(tag,exist_ok=True)
        subprocess.run([BIN,'--process',f'{src}/{nm}.wav',o]+extra,check=True)
        out[nm]=o
    return out
def analyse(src,tag,names,extra,labels=('mute','open')):
    run(tag,src,extra,names)
    res={'mute':[], 'open':[], 'mid':[]}
    per={}
    for nm in names:
        ref=ld(f'{src}/{nm}.wav'); y=ld(f'{tag}/{nm}.wav')
        rb=band(ref); yb=band(y)
        rows={'mute':[], 'open':[], 'mid':[]}
        for s,p,t15 in events(nm):
            a=s+int(.02*sr); b=s+int(.12*sr)
            if b>len(ref): continue
            cls='mute' if t15<120 else 'open' if t15>=500 else 'mid'
            r=np.sqrt(np.mean(rb[a:b]**2)); q=np.sqrt(np.mean(yb[a:b]**2))
            if r<1e-5: continue
            rows[cls].append(20*np.log10(q/r+1e-12))
        per[nm]={k:np.array(v) for k,v in rows.items()}
        for k in rows: res[k]+=rows[k]
    return per,{k:np.array(v) for k,v in res.items()}
def fmt(a):
    return 'n=%3d med %6.2f p10 %6.2f p90 %6.2f min %6.2f'%(len(a),np.median(a),np.percentile(a,10),np.percentile(a,90),a.min()) if len(a) else 'n=0'
if __name__=='__main__':
    src=sys.argv[1]; tag=sys.argv[2]; extra=sys.argv[3:]
    for title,names in [('DEV',['A02','A03','A01','B02']),('HOLD-OUT',['A04','A06','B01'])]:
        per,res=analyse(src,tag,names,extra)
        print('==',title)
        for nm in names:
            print(' ',nm,'mute',fmt(per[nm]['mute']),'| open',fmt(per[nm]['open']),'| mid',fmt(per[nm]['mid']))
        print('  ALL mute',fmt(res['mute'])); print('  ALL open',fmt(res['open'])); print('  ALL mid ',fmt(res['mid']))
