# feature: Ef(tau_f) > T  AND  Ef > R * min(Ef over previous M ms). Fit: nat + odd di. Test: even di (held-out), low.
exec(open('../../gojira-measurements/v3/iterations/04-tc09-e-rise.py').read().split("rows=[]")[0])
from scipy.ndimage import minimum_filter1d
def feat(ser,tf,M,Rdb,Tdb):
    Ef=smooth(A[ser],tf); m=minimum_filter1d(Ef,size=int(M*48),origin=(int(M*48)-1)//2)  # causal window [i-size+1,i]
    return (Ef>10**(Tdb/20))&(Ef>10**(Rdb/20)*m)
def ev(ser,idx=None):
    o=OBS[ser]; return [o[i] for i in range(len(o)) if idx is None or i in idx]
def err(ser,F,idx=None):
    return np.array([min(cross(F,s),60)-td for n,s,td in ev(ser,idx)])
odd=set(range(1,18,2)); even=set(range(0,18,2))
rows=[]
for tf in (0.5,1,2):
  for M in (2,4,8,16):
    for Rdb in (1,2,3,4,6,8):
      for Tdb in range(-80,-50,4):
        Fn=feat('nat',tf,M,Rdb,Tdb); Fd=feat('di',tf,M,Rdb,Tdb)
        e=np.concatenate([err('nat',Fn),err('di',Fd,odd)])
        rows.append((np.mean(np.abs(e)),tf,M,Rdb,Tdb))
rows.sort(key=lambda r:r[0]); print('top fits (nat + odd di):')
for r in rows[:5]: print('  tf %.1f M %d R %d dB T %d loss %.2f'%(r[1],r[2],r[3],r[4],r[0]))
for r in rows[:3]:
    _,tf,M,Rdb,Tdb=r; print('cand tf %.1f M %d R %d T %d'%(tf,M,Rdb,Tdb))
    for nm,ser,idx in (('nat(fit)','nat',None),('di odd(fit)','di',odd),('di even(HELD)','di',even),('low(HELD)','low',None)):
        e=err(ser,feat(ser,tf,M,Rdb,Tdb),idx); miss=sum(1 for v,(n,s,td) in zip(e,ev(ser,idx)) if v+td>=60)
        print('   %-14s N=%2d median|err| %.2f p90|err| %.2f bias %.2f missed %d'%(nm,len(e),np.median(abs(e)),np.percentile(abs(e),90),np.median(e),miss))
