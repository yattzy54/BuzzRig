import csv,math,struct,subprocess,os,sys
SR=48000; S=sys.argv[1]; cfg=eval(sys.argv[2]) if len(sys.argv)>2 else {'LM':'3'}
rows=list(csv.reader(open('docs/archive/v2/runs/2026-12-19-v2/di-items.tsv'),delimiter='\t'))[1:]
def rdf(p):
    d=open(p,'rb').read(); i=12
    while i<len(d):
        cid=d[i:i+4]; sz=struct.unpack('<I',d[i+4:i+8])[0]
        if cid==b'fmt ': fmt=struct.unpack('<HHIIHH',d[i+8:i+24])
        if cid==b'data': return list(struct.unpack('<%df'%(sz//4),d[i+8:i+8+sz])[0::fmt[1]])
        i+=8+sz+(sz&1)
W=int(.1*SR)
def wins(y): return [10*math.log10(sum(v*v for v in y[a:a+W])/W+1e-20) for a in range(0,len(y)-W,W)]
tot_bad=0; tot_n=0
for r in rows:
    nm=r[1].split(' ')[0]
    for st in (-12,-5,7):
        f0=f'{S}/regh_{nm}_{st}_head.wav'; f1=f'{S}/regc_{nm}_{st}.wav'
        if not os.path.exists(f0): subprocess.run([f'{S}/pitch_head',r[2],f0,str(st)],check=True,capture_output=True)
        subprocess.run([f'{S}/pitch_cand',r[2],f1,str(st)],check=True,capture_output=True)
        a=wins(rdf(f0)); b=wins(rdf(f1)); n=min(len(a),len(b))
        tot=10*math.log10(sum(10**(b[i]/10) for i in range(n))/sum(10**(a[i]/10) for i in range(n)))
        d=[(b[i]-a[i],i) for i in range(n) if a[i]>-80]; bad=[(x,i) for x,i in d if x<=-0.5]
        # inputs: window in head output vs next window
        desc=[]
        for x,i in bad:
            nxt=a[i+1]-a[i] if i+1<n else 0; prv=a[i]-a[i-1] if i>0 else 0
            kind='pre-attack' if nxt>=10 else ('tail' if prv<=-6 else 'OTHER')
            desc.append(f'{i*.1:.1f}s {x:+.1f}dB {kind}')
        ds=sorted(x for x,_ in d)
        print(f'{nm} st{st:+d} N{len(d)} total {tot:+.3f} dB median {ds[len(ds)//2]:+.3f} p1 {ds[len(ds)//100]:+.2f} bad(<=-0.5): {len(bad)} ' + '; '.join(desc[:6]), flush=True)
