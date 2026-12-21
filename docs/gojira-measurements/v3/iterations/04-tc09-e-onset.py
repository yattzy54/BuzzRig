exec(open('../../gojira-measurements/v3/iterations/04-tc09-e-rise.py').read().split("rows=[]")[0])
db=lambda v:20*np.log10(v+1e-12)
print('ser note td | t_on (max 1ms rise of HP226 env tau0.25, within 0..30ms) rise dB | td - t_on')
for ser in ('nat','low','di'):
    E=smooth(A[ser],0.25); L=db(E)
    d=[]
    for n,s,td in OBS[ser]:
        seg=L[s:s+30*48]; k=48  # 1 ms rise
        rise=seg[k:]-seg[:-k]; i=np.argmax(rise); ton=(i+k/2)/48.
        d.append(td-ton); print('%-4s %-10s td %5.2f | t_on %5.2f rise %5.1f | %6.2f'%(ser,str(n)[:10],td,ton,rise[i],td-ton))
    d=np.array(d); print('  ',ser,'td-t_on median %.2f p90|.| %.2f'%(np.median(d),np.percentile(abs(d),90)))
