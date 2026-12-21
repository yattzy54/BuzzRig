# Compact TC-09 verdict for accept-<TAG>.csv: FFT filter; PASS cell = median<=1.5 and p90<=3 dB (20-60, 60-120 Hz, 0-20 and 20-100 ms, 4 series).
import csv,sys,numpy as np
def load(p):
    R={}
    for r in csv.DictReader(open(p)):
        if r['filter']!='fft0': continue
        R.setdefault((r['series'],r['window'],r['band']),[]).append(abs(float(r['err_db'])))
    return R
def st(v): v=np.sort(v); return np.median(v), v[int(np.ceil(.9*len(v)))-1], v[int(np.ceil(.95*len(v)))-1]
def summ(p, quiet=False):
    R=load(p); n=0; tot=0; line=[]
    for ser in ('di','tempo','low','nat'):
        for w in ('w0_20','w20_100'):
            for b in ('sub_20_60','low_60_120'):
                m,p90,p95=st(R[(ser,w,b)]); ok=m<=1.5 and p90<=3; n+=ok; tot+=1
                line.append('%s/%s/%s %.2f/%.2f %s'%(ser,w[1:],b[:3] if b=='sub_20_60' else 'low',m,p90,'P' if ok else 'F'))
    g=max(st(R[(s,w,'atk_1k_5k')])[1] for s in ('di','tempo','low','nat') for w in ('w0_20','w20_100'))
    gb=max(st(R[(s,w,'body_120_250')])[1] for s in ('di','tempo','low','nat') for w in ('w0_20','w20_100'))
    allp90=np.mean([st(R[k])[1] for k in R if k[2] in('sub_20_60','low_60_120')])
    if not quiet: print('\n'.join(line))
    return n,tot,g,gb,allp90
if __name__=='__main__':
    for p in sys.argv[1:]:
        n,t,g,gb,a=summ(p,quiet=len(sys.argv)>2); print('%s: PASS %d/%d  max p90 1-5k %.2f  body %.2f  mean p90(20-120) %.2f'%(p.split('accept-')[-1],n,t,g,gb,a))
