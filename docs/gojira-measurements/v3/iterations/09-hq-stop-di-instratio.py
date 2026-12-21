import json,sys,math
SR=48000; S=sys.argv[1]
ev=json.load(open(S+'/di/events.json'))
for st in (-12,-5,7):
    L=[(int(a[1]),float(a[2])) for a in (l.split() for l in open(f'{S}/log_{st}.txt') if l.startswith('H '))]
    print('st',st,'hops',len(L))
    for e in ev:
        if e['tier']!='A': continue
        p=e['pos']
        # frames whose input time (frame end) in [p, p+60ms]; frame emitted ~ latency later
        w=[v for t,v in L if p<=t<=p+0.060*SR]
        w2=[v for t,v in L if p+0.060*SR<t<=p+0.120*SR]
        print(f"  {e['di']} {e['t_src']:6.2f} n={len(w)} instRatio dB min {min(w) if w else 0:6.1f} med {sorted(w)[len(w)//2] if w else 0:6.1f} gate(<-10): {sum(v<-10 for v in w)}/{len(w)} | 60-120ms min {min(w2):6.1f} gate {sum(v<-10 for v in w2)}/{len(w2)}")
