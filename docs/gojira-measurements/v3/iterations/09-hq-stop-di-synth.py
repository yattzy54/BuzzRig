import math,random,struct,subprocess,sys
SR=48000; S=sys.argv[1]
def wr(p,x):
    d=struct.pack('<%df'%len(x),*x); hdr=b'RIFF'+struct.pack('<I',36+len(d))+b'WAVEfmt '+struct.pack('<IHHIIHH',16,3,1,SR,SR*4,4,32)+b'data'+struct.pack('<I',len(d)); open(p,'wb').write(hdr+d)
def rdf(p):
    d=open(p,'rb').read(); i=12
    while i<len(d):
        cid=d[i:i+4]; sz=struct.unpack('<I',d[i+4:i+8])[0]
        if cid==b'fmt ': fmt=struct.unpack('<HHIIHH',d[i+8:i+24])
        if cid==b'data': return list(struct.unpack('<%df'%(sz//4),d[i+8:i+8+sz])[0::fmt[1]])
        i+=8+sz+(sz&1)
r=random.Random(3)
def harm(f0,n,off=0,tau=None,ph=None):
    ph=ph or [r.uniform(0,6.28) for _ in range(12)]
    return [sum((1/k)*math.sin(2*math.pi*f0*k*(i+off)/SR+ph[k])*(math.exp(-((i)/SR)*(1+.5*k)/tau) if tau else 1) for k in range(1,12)) for i in range(n)]
sig={}
# steady notes with slow vibrato-free sustain, 41..196 Hz fundamentals, level -30 dBFS
for f in (41.2,82.4,110,196): x=harm(f,int(3*SR)); pk=max(map(abs,x)); sig[f'steady{f}']=[0.03*v/pk for v in x]
# slow natural decay (tau 1.5 s) 82.4 Hz, 3 s: no stop
x=harm(82.4,int(3*SR),tau=1.5); pk=max(abs(v) for v in x); sig['decay82']=[0.1*v/pk for v in x]
# tremolo picking: 110 Hz re-picked every 62.5 ms (16 Hz), each pick tau 45 ms, 4 s, plus bleed of previous
n=int(4*SR); y=[0.0]*n; pick=int(.0625*SR)
for p in range(0,n-pick*2,pick):
    seg=harm(110,int(.25*SR),tau=.045)
    for i,v in enumerate(seg):
        if p+i<n: y[p+i]+=v
pk=max(map(abs,y)); sig['tremolo16Hz']=[0.1*v/pk for v in y]
# palm-mute chug: 82.4 Hz hits 120 ms apart, tau 60 ms, stop by 3 ms fade at 90 ms
y=[0.0]*n; pick=int(.12*SR)
for p in range(0,n-pick*2,pick):
    seg=harm(82.4,int(.09*SR),tau=.06); m=int(.003*SR)
    for i in range(len(seg)): seg[i]*= 1 if i<len(seg)-m else (len(seg)-i)/m
    for i,v in enumerate(seg): y[p+i]+=v
pk=max(map(abs,y)); sig['chug']=[0.1*v/pk for v in y]
def db(s): return 10*math.log10(sum(v*v for v in s)/max(1,len(s))+1e-20)
W=int(.05*SR)
for name,x in sig.items():
    wr(f'{S}/syn_{name}.wav',x)
    for st in (-12,-5,7):
        o={}
        for tag in ('head','cand'):
            subprocess.run([f'{S}/pitch_{tag}',f'{S}/syn_{name}.wav',f'{S}/syn_{name}_{tag}.wav',str(st)],check=True,capture_output=True); o[tag]=rdf(f'{S}/syn_{name}_{tag}.wav')
        a,b=o['head'],o['cand']; n2=min(len(a),len(b)); mx=max(abs(a[i]-b[i]) for i in range(n2)); pa=max(abs(v) for v in a[:n2])
        ws=[(db(b[k:k+W])-db(a[k:k+W]),k) for k in range(0,n2-W,W) if db(a[k:k+W])>-80]
        tot=db(b)-db(a); wmin=min(ws) if ws else (0,0)
        print(f'{name:12} st{st:+d} total {tot:+.3f} dB  worst50ms {wmin[0]:+.2f} dB @ {wmin[1]/SR:.2f}s  max|diff| {20*math.log10(mx/pa+1e-12):7.1f} dB re peak')
