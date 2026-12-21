import numpy as np
from common import *
from evalpalm import band
for srt in (44100,96000):
    res={'mute':[],'open':[]}
    for nm in ['A02','A03','A01','B02']:
        ref=ld(f'sr{srt}/back_ref/{nm}.wav'); y=ld(f'sr{srt}/proc/{nm}_48.wav'); n=min(len(ref),len(y)); rb,yb=band(ref[:n]),band(y[:n])
        for s,p,t15 in events(nm):
            a=s+int(.02*sr); b=s+int(.12*sr)
            if b>n: continue
            cls='mute' if t15<120 else 'open' if t15>=500 else None
            if cls: 
                r=np.sqrt(np.mean(rb[a:b]**2)); 
                if r>1e-5: res[cls].append(20*np.log10(np.sqrt(np.mean(yb[a:b]**2))/r))
    print(srt,{k:(round(float(np.median(v)),2),len(v)) for k,v in res.items()})
