# Summary of m1ext-<TAG>.csv: per series/window/band floor, excluded, N, median, p95 of |err|; Legacy M1 target median<=1 dB and p95<=3 dB.
import csv,sys,numpy as np
D={};X={}
for r in csv.DictReader(open(sys.argv[1])):
    k=(r['series'],r['window'],r['band'])
    if r['err_db']=='': X[k]=X.get(k,0)+1
    else: D.setdefault(k,[]).append(abs(float(r['err_db'])))
npass=nfail=0; out=[]
for k in sorted(set(D)|set(X)):
    v=np.sort(D.get(k,[]))
    if len(v)==0: out.append('%s %s %s: N=0 excl=%d НЕ ПРОВЕРЕНО'%(*k,X.get(k,0))); continue
    m=np.median(v); p95=v[int(np.ceil(.95*len(v)))-1]; ok=m<=1 and p95<=3; npass+=ok; nfail+=not ok
    out.append('%-6s %-9s %-9s N=%4d excl=%3d median %5.2f p95 %6.2f %s'%(*k,len(v),X.get(k,0),m,p95,'PASS' if ok else 'FAIL'))
print('\n'.join(out)); print('floor -90 dB; cells PASS %d FAIL %d'%(npass,nfail))
