# per-series p90 (mean of 0-20 / 20-100 windows, mean of 20-60 and 60-120 Hz bands) + PASS count + guards, one line per CSV
import csv,sys,numpy as np
sys.path.insert(0,'.')
for p in sys.argv[1:]:
    R={}
    for r in csv.DictReader(open(p)):
        if r['filter']=='fft0': R.setdefault((r['series'],r['window'],r['band']),[]).append(abs(float(r['err_db'])))
    def q(k,f): v=np.sort(R[k]); return f(v)
    p90=lambda v:v[int(np.ceil(.9*len(v)))-1]
    ok=0; per=[]
    for s in ('di','tempo','low','nat'):
        x=[]
        for w in ('w0_20','w20_100'):
            for b in ('sub_20_60','low_60_120'):
                k=(s,w,b); m=q(k,np.median); pp=q(k,p90); ok+= (m<=1.5 and pp<=3); x.append(pp)
        per.append('%s %.1f'%(s,np.mean(x)))
    g=max(q((s,w,'atk_1k_5k'),p90) for s in ('di','tempo','low','nat') for w in ('w0_20','w20_100'))
    print('%-26s PASS %2d/16 | p90: %s | 1-5k max %.1f'%(p.replace('accept-','').replace('.csv',''),ok,' '.join(per),g))
