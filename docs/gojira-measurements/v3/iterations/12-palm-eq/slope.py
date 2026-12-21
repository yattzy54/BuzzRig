from common import *
def lbdb(x):
    lb=bp(x,145,1); a=1-np.exp(-1/(0.002*sr))
    ms=sg.lfilter([a],[1,-(1-a)],lb**2); return 10*np.log10(ms+1e-14)
W=int(0.015*sr)
def slopes(db): 
    s=np.zeros_like(db); s[W:]=(db[W:]-db[:-W])/0.015; return s   # dB/s
def stats(a,name):
    a=np.array(a); print('  %-22s n=%3d  p10 %7.0f med %7.0f p90 %7.0f dB/s'%(name,len(a),*np.percentile(a,[10,50,90])))
for nm,lab in [('A02','mute'),('A03','mute'),('A01','open'),('B02','open'),('A04','mixed'),('A06','mixed'),('B01','mixed')]:
    x=ld(f'postm12/{nm}.wav'); db=lbdb(x); sl=slopes(db)
    m=[];o=[]
    for s,p,t15 in events(nm):
        a=s+int(.02*sr); b=s+int(.12*sr)
        if b>len(x): continue
        w=np.percentile(sl[a:b],20)    # steepest-ish fall in window
        (m if t15<120 else o if t15>=500 else []).append(w)
    print(nm,lab); 
    if m: stats(m,'mute p20 slope')
    if o: stats(o,'open p20 slope')
for src in ['dyn0','dynm12']:
    x=ld(f'{src}/DYN.wav'); db=lbdb(x); sl=slopes(db)
    print(src,'chord 7.1-9.5 s p20/p50/p80',np.percentile(sl[int(7.1*sr):int(9.5*sr)],[20,50,80]).round(0),' palm 10-12 s',np.percentile(sl[10*sr:12*sr],[20,50,80]).round(0))
