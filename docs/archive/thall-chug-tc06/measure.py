"""TC-06: compare onset-aligned band energy against captured Thall outputs."""
import array
import csv
import math
import subprocess as sp
import sys
import tempfile
from pathlib import Path
from statistics import median

BASE = Path(__file__).resolve().parent
TC02 = BASE.parent / 'thall-chug'
TC05 = BASE.parent / 'thall-chug-tc05'
SR = 48000

def decode(path):
    return array.array('f', sp.check_output(['ffmpeg', '-v', 'error', '-i', str(path), '-af', 'pan=mono|c0=c0', '-f', 'f32le', '-']))

def wav(path, samples):
    sp.run(['ffmpeg', '-v', 'error', '-y', '-f', 'f32le', '-ar', str(SR), '-i', '-', '-c:a', 'pcm_f32le', str(path)], input=samples.tobytes(), check=True)

def band(path, low, high):
    filters = f'highpass=f={low}:p=2,highpass=f={low}:p=2,lowpass=f={high}:p=2,lowpass=f={high}:p=2'
    return array.array('f', sp.check_output(['ffmpeg', '-v', 'error', '-i', str(path), '-af', 'pan=mono|c0=c0,'+filters, '-f', 'f32le', '-']))

def rms(x, a, b):
    return 10*math.log10(max(1e-20, sum(v*v for v in x[a:b])/max(1,b-a)))

def onsets(path):
    x = band(path, 800, 6000)
    events=[]
    for r in csv.DictReader(open(TC02/'inputs/segments.csv')):
        if r['type']!='di': continue
        start,end=int(r['start_sample']),int(r['end_sample'])
        env=[10**(rms(x,p,p+480)/20) for p in range(start,end-480,240)]
        threshold=max(.001,sorted(env)[len(env)*3//4]*.35)
        hits=[]
        for i in range(2,len(env)-1):
            p=start+i*240
            if env[i]>threshold and env[i]>1.65*max(env[i-2:i]) and (not hits or p-hits[-1]>=int(.045*SR)):
                hits.append(p)
        for i,p in enumerate(hits): events.append((r['name'],p,hits[i+1] if i+1<len(hits) else end))
    return events

def tempo_input(path):
    x=array.array('f'); events=[]
    for bpm in (120,180,240):
        for level in (-30,-18):
            x.extend([0]*int(.3*SR))
            interval=round(SR*15/bpm)
            for i in range(8):
                start=len(x); is_open=i in (3,7)
                n=interval if i!=7 else int(.3*SR)
                raw=[]
                for j in range(n):
                    t=j/SR
                    env=min(1,t/.002)*min(1,(n-j)/(.005*SR))*math.exp(-t/(.20 if is_open else .035))
                    raw.append(env*sum(math.sin(2*math.pi*55*k*t+.37*k)*math.exp(-t*k/.12)/k for k in range(1,65)))
                peak=max(map(abs,raw)); x.extend(v*10**(level/20)/peak for v in raw)
                events.append((f'{bpm}bpm_{level}_{"open" if is_open else "mute"}',start,start+n))
    wav(path,x); return events

def ref_render(src,path,c,ref):
    x=decode(src).tobytes(); data=bytes(49152*4)+x+bytes(2048+(-len(x))%2048)
    y=sp.run([ref,str(c/100),'0.5'],input=data,stdout=sp.PIPE,stderr=sp.DEVNULL,check=True).stdout
    out=array.array('f',y[(49152+11)*4:(49152+11)*4+len(x)])
    assert len(out)*4==len(x)
    if c==0: assert out.tobytes()==x
    wav(path,out)

def render(exe,src,dst,c,amp=False):
    args=[exe,'--in',str(src),'--out',str(dst),'--set',f'chug={c}','--compensate-latency','--quiet']
    args+=['--program','0'] if amp else ['--all-off']
    sp.run(args,check=True,stdout=sp.DEVNULL)

def metrics(path,events):
    a,b=band(path,1000,5000),band(path,120,250)
    return [(rms(a,s,min(e,s+960)),rms(b,s+960,min(e,s+4800)),rms(b,max(s+960,e-960),e)) for _,s,e in events]

def run(baseline,candidate,reference):
    with tempfile.TemporaryDirectory() as tmp:
        tmp=Path(tmp); tempo=BASE/'tempo.wav'; tev=tempo_input(tempo)
        di=TC02/'inputs/tc02_di.wav'; dev=onsets(di)
        slots=list(csv.DictReader(open(TC05/'inputs/chug_slots.csv')))
        low=[(r['slot'],int(float(r['start_s'])*SR),int((float(r['start_s'])+2)*SR)) for r in slots]
        results=[]
        for name,src,events in [('di',di,dev),('tempo',tempo,tev),('low',TC05/'inputs/tc05_chug_in.wav',low)]:
            dry={};
            for c in (0,25,50,75,100):
                for label,exe in [('thall',reference),('before',baseline),('after',candidate)]:
                    path=tmp/f'{label}.wav'
                    if label=='thall':
                        if name=='di': path=TC02/f'raw/thall_fmid_chug{c:03d}_di_p1.wav'
                        elif name=='low': path=TC05/f'raw/thall_0.5_{c}.wav'
                        else: ref_render(src,path,c,exe)
                    else: render(exe,src,path,c)
                    m=metrics(path,events)
                    if c==0: dry[label]=m
                    else:
                        for i,(tag,s,e) in enumerate(events):
                            delta=[v-u for v,u in zip(m[i],dry[label][i])]
                            if label=='thall': results.append([name,tag,s,e,c,*delta])
                            else:
                                row=results[-len(events)+i]; row.extend(delta); row.extend(d-t for d,t in zip(delta,row[5:8]))
        with open(BASE/'attack-body.csv','w') as f:
            csv.writer(f).writerows([['series','event','start','end','chug','ref_attack','ref_body','ref_recovery','before_attack','before_body','before_recovery','before_attack_error','before_body_error','before_recovery_error','after_attack','after_body','after_recovery','after_attack_error','after_body_error','after_recovery_error'],*results])
        for name in ('di','tempo','low'):
            for label,offset in [('before',11),('after',17)]:
                for i,bandname in enumerate(('attack','body','recovery')):
                    values=sorted(abs(r[offset+i]) for r in results if r[0]==name)
                    print(name,label,bandname,'median',round(median(values),3),'p90',round(values[math.ceil(.9*len(values))-1],3),flush=True)
        for exe,label in [(baseline,'before'),(candidate,'after')]:
            for c in (0,100):
                render(exe,di,BASE/f'{label}_amp_{c}.wav',c,True)

if __name__=='__main__': run(*sys.argv[1:])
