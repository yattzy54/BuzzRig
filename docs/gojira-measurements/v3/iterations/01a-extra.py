import struct, subprocess, sys, wave, itertools
from pathlib import Path
exe, work = sys.argv[1], Path(sys.argv[2]); work.mkdir(parents=True, exist_ok=True)
def mk(sr):
    p = work/f'imp{sr}.wav'; n = 3*sr; k = sr
    w = wave.open(str(p),'wb'); w.setnchannels(2); w.setsampwidth(3); w.setframerate(sr)
    fr = bytearray()
    for i in range(n):
        v = int(0.1259*8388607) if i==k else 0
        b = struct.pack('<i', v)[:3]; fr += b+b
    w.writeframes(bytes(fr)); w.close(); return p, k
def rd(p):
    w = wave.open(str(p)); n=w.getnframes(); d=w.readframes(n); ch=w.getnchannels(); sw=w.getsampwidth()
    out=[]
    for i in range(n):
        o=(i*ch)*sw; out.append(int.from_bytes(d[o:o+sw],'little',signed=True))
    return out
import runpy
samples=runpy.run_path('docs/gojira-measurements/v3/iterations/00b-od-drt.py')['samples']
bad=0
for sr in (44100,96000):
    inp,k = mk(sr)
    for hq,wow,mix,pedal in itertools.product((0,1),(0,1),(0,100),(0,50)):
        if wow==0 and (mix or pedal): continue
        out = work/f'o{sr}-{hq}-{wow}-{mix}-{pedal}.wav'
        cmd=[exe,'--in',str(inp),'--out',str(out),'--all-off','--print-latency','--quiet','--alloc-check']
        for kk,v in dict(pitchHq=hq,pitchSecOn=1,wowOn=wow,wowMix=mix,wowPedal=pedal,octOn=0).items(): cmd+=['--set',f'{kk}={v}']
        r=subprocess.run(cmd,capture_output=True,text=True); t=r.stdout+r.stderr
        vals=dict(l.split('\t',1) for l in t.splitlines() if l.count('\t')==1)
        lat=int(vals['latency_samples']); d=samples(out)[0::2]
        pk=max(range(len(d)),key=lambda i:abs(d[i]))
        # mix>0 with pedal moves pitch: only check onset-peak alignment for pedal==0
        ok = abs(pk-k-lat)<=1 or pedal>0
        bad += not ok
        print(sr,'hq',hq,'wow',wow,'mix',mix,'pedal',pedal,'rep',lat,'meas',pk-k,'allocs',vals.get('alloc_check_new_calls'),'PASS' if ok else 'FAIL', '(pedal>0: info only)' if pedal>0 else '')
print('bad',bad)
