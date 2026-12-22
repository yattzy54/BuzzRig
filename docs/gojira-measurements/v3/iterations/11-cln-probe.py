#!/usr/bin/env python3
'''11-cln / 11-rust: усиление Amp по уровням (розовый шум) и S3 для RST. Аргументы как у 11-cln-chain.py.'''
import sys; sys.dont_write_bytecode=True
from pathlib import Path
src=open(Path(__file__).with_name('11-cln-chain.py')).read().split("with ThreadPoolExecutor")[0]
exec(compile(src,'chain','exec'))
rng=np.random.default_rng(1); n=SR*10
X=np.fft.rfft(rng.standard_normal(n)); f=np.fft.rfftfreq(n,1/SR); X[1:]/=np.sqrt(f[1:]); X[(f<30)|(f>16000)]=0
p=np.fft.irfft(X,n); p/=np.sqrt(np.mean(p**2))
TH[:]=[40,50]+TH+[10000]
amp=dict(OAMP,cabSecOn=0)
from concurrent.futures import ThreadPoolExecutor
def one(l):
    x=p*10**(l/20); g=goj(f'p{l}g',x,G(1,0,0)); o=ours(f'p{l}o',np.stack([x,x],1),amp); xi=np.stack([x,x],1)
    sx=spec(xi); return l, spec(g)-sx, spec(o)-sx
print(a.mode,'pink RMS dBFS: gain Gojira / ours / delta'); print('        '+' '.join(f'{b:>5}' for b in TH))
with ThreadPoolExecutor(4) as ex:
    for l,g,o in ex.map(one,(-60,-48,-36,-24,-15)):
        for nm,v in (('G',g),('O',o),('d',o-g)): print(f'{l:4d} {nm}  '+' '.join(f'{q:+5.1f}' for q in v))
# NAM switch check
y0=ours('n0',np.stack([p,p],1)*.05,dict(amp,ampUseNam=0)); y1=ours('n1',np.stack([p,p],1)*.05,dict(amp,ampUseNam=1)); print('ampUseNam 0/1 max diff',abs(y0-y1).max())
if a.mode=='rst':
    seg=[r for r in csv.DictReader(open(a.archive/'v2/inputs/synthetic/segments.csv')) if r['input']=='S3' and r['description'].startswith('[')]
    s3=C.load(a.archive/'v2/inputs/synthetic/S3.wav')[:,0]; xs=np.stack([s3,s3],1)
    R={'Amp Gojira свежий':goj('s3a',s3,G(1,0,0)),'Amp Gojira 19.12':C.load(C.REF/'amp_1_gain_0.5.wav'),'наш Amp':ours('s3o',xs,amp),
       'Amp+Cab Gojira свежий':goj('s3b',s3,G(1,1,0)),'Amp+Cab Gojira 19.12':C.load(C.REF/'amp_cab_1_central.wav'),'наш Amp+Cab':ours('s3c',xs,OAMP)}
    def lv(x,r):
        m=(int(r['start_sample'])+int(r['end_sample']))//2; y=x[m-12000:m+12000,0]; f0=float(r['description'][1:r['description'].index(']')])
        return 20*np.log10(2*abs(np.mean(y*np.exp(-2j*np.pi*f0*np.arange(len(y))/SR)))+1e-12)
    for r in seg:
        d=r['description']
        if d.startswith('[55]') or (d.startswith(('[110]','[1000]')) and ('-48' in d or '-36' in d)): print(d.ljust(16),' '.join(f'{k}: {lv(v,r):6.1f};' for k,v in R.items()))
