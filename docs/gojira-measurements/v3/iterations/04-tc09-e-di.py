exec(open('../../gojira-measurements/v3/iterations/04-tc09-e-rise.py').read().split("rows=[]")[0])
print('per event: ser note td_ms | env HP226 tau2 (dBFS) at slot start, at td | slow tau8 at td | dB(fast/slow) at td | max slope dB/ms in td-2..td')
for ser in ('nat','low','di'):
    Ef=smooth(A[ser],2); Es=smooth(A[ser],8); db=lambda v:20*np.log10(v+1e-12)
    for n,s,td in OBS[ser]:
        i=s+int(td*48); i0=s
        d=db(Ef[i-96:i+1]); sl=np.max(np.diff(d))*48 if len(d)>2 else 0
        print('%-4s %-10s td %5.2f | %6.1f %6.1f | %6.1f | %5.1f | %5.1f'%(ser,str(n)[:10],td,db(Ef[i0]),db(Ef[i]),db(Es[i]),db(Ef[i])-db(Es[i]),sl))
