"""Run in thall-chug-tc05 with paths to buzzrig_render and compiled reference.mm."""
import array, math, sys, tempfile, subprocess as sp, csv
from pathlib import Path
from wavio import SR, write_mono24, read_wav
from concurrent.futures import ThreadPoolExecutor

def sine(st):
    w=2*math.pi*82.4069*2**(st/12)/SR
    return [10**(-18/20)*math.sin(w*i)*min(1,i/240,max(0,(SR-i)/240)) for i in range(72000)]

def chain(job):
    mode,st,c=job
    path=td/f'{mode}_{st}_{c}.wav'
    sp.run([sys.argv[1],'--all-off','--in',td/'source.wav','--out',path,'--set',f'transpose={st}',
            '--set','pitchHq='+str(int(mode=='hq')),'--set',f'chug={c}','--compensate-latency','--quiet'],check=True)
    return job,read_wav(path)[1][0]

def fund(x,st):
    omega=2*math.pi*82.4069*2**(st/12)/SR
    y=[v*(1-math.cos(2*math.pi*i/24000)) for i,v in enumerate(x[19200:43200])]
    return 20*math.log10(2*math.hypot(*(sum(v*f(omega*i) for i,v in enumerate(y))
                                      for f in (math.sin,math.cos)))/len(y))

keys=[(mode,st) for mode in ('natural','live','hq') for st in (0,-4,-7,-10,-12)]
levels=[0,25,50,75,100]
with tempfile.TemporaryDirectory() as tmp,open('held.csv','w') as f:
    td=Path(tmp)
    write_mono24(td/'source.wav',sine(0))
    with ThreadPoolExecutor(3) as pool:
        full=dict(pool.map(chain,[(m,s,c) for m,s in keys if m!='natural' for c in levels]))
    src=td/'all.wav'
    write_mono24(src,[v for m,s in keys for v in (sine(s) if m=='natural' else full[m,s,0])])
    x=array.array('f',read_wav(src)[1][0]).tobytes()
    out=csv.writer(f)
    out.writerow(['mode','E2_interval','chug','thall_delta','buzz_delta','chain_delta','error','chain_error'])
    for c in levels:
        data=bytes(49152*4)+x+bytes(2048+(-len(x))%2048)
        y=sp.run([sys.argv[2],str(c/100),'0.5'],input=data,stdout=sp.PIPE,stderr=sp.PIPE,check=True).stdout
        th=array.array('f',y[(49152+11)*4:][:len(x)])
        assert len(th)==len(x)//4 and (c or th.tobytes()==x)
        sp.run([sys.argv[1],'--all-off','--in',src,'--out',td/'bz.wav','--set',f'chug={c}','--compensate-latency','--quiet'],check=True)
        bz=read_wav(td/'bz.wav')[1][0]
        def amps(signal):
            return [fund(signal[i*72000:(i+1)*72000],s) for i,(m,s) in enumerate(keys)]
        a,b=amps(th),amps(bz)
        if c==0: ra,rb=a,b
        for i,(m,s) in enumerate(keys):
            da,db=a[i]-ra[i],b[i]-rb[i]
            dc=None if m=='natural' else fund(full[m,s,c],s)-fund(full[m,s,0],s)
            out.writerow([m,s,c]+['' if v is None else round(v,4) for v in (da,db,dc,db-da,None if dc is None else dc-da)])
        f.flush()

