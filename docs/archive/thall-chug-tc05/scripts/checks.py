"""Run in thall-chug-tc05 with buzzrig_render path as argv[1]."""
import sys, subprocess as sp, tempfile, math, csv, struct, wave
from pathlib import Path
from wavio import read_wav
from itertools import product

def stimulus(sr,stereo):
    path=td/'chords.wav'
    with wave.open(str(path),'wb') as w:
        w.setparams((2 if stereo else 1,2,sr,0,'NONE','NONE'))
        data=bytearray()
        for i in range(2*sr):
            t=i/sr
            u=t%1
            env=max(0,min(1,u/.005,(.65-u)/.01))
            v=int(2200*env*sum(math.sin(2*math.pi*f*u) for f in (41.2034,61.7354,82.4069,123.47,164.81)))
            data+=struct.pack('<h',v)*(1+stereo)
        w.writeframes(data)
    return path

def render(path,block,hq,st,c,*args):
    out=td/'out.wav'
    cmd=[sys.argv[1],'--in',path,'--out',out,'--block',str(block),'--all-off','--set',f'pitchHq={hq}',
         '--set',f'transpose={st}','--set',f'chug={c}','--set',f'stereoIn={stereo}','--print-latency',
         '--compensate-latency','--alloc-check','--quiet',*args]
    log=sp.check_output(cmd,text=True)
    assert 'alloc_check_new_calls\t0\n' in log and 'alloc_check_probe_active\t1' in log, log
    rate,(a,b)=read_wav(out)
    assert rate==sr and all(map(math.isfinite,a)) and a==b
    return a,log.splitlines()[0]

with tempfile.TemporaryDirectory() as tmp,open('checks.csv','w') as f:
    td=Path(tmp)
    w=csv.writer(f)
    w.writerow(['sr','stereo','hq','st','block','latency','block_diff','peak','step','silence_peak'])
    for sr,stereo in product([44100,48000,96000],[0,1]):
        src=stimulus(sr,stereo)
        for hq,st in product([0,1],[0,-12,-5,7]):
            for block in (512,64,1024):
                x,pdc=render(src,block,hq,st,100)
                if block==512: ref=x
                diff=max(abs(a-b) for a,b in zip(x,ref))
                w.writerow([sr,stereo,hq,st,block,pdc,diff,max(map(abs,x)),
                            max(abs(a-b) for a,b in zip(x,x[1:])),max(map(abs,x[int(.95*sr):int(.99*sr)]))])
        dry,_=render(src,512,0,0,0)
        assert dry==read_wav(src)[1][0]
        auto,_=render(src,64,0,-5,0,'--automate-env','pitchHq=0:0:1,0.75:1:1,1.75:0',
                      '--automate-env','chug=0:0:1,0.25:100:1,0.5:0:1,1.25:100:1,1.5:0')
        print(sr,stereo,'switch peak',max(map(abs,auto)),'step',max(abs(a-b) for a,b in zip(auto,auto[1:])),flush=True)

