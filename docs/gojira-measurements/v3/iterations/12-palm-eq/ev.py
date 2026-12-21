from common import *
HP=sg.butter(4,600,'hp',fs=sr,output='sos')
for nm,lab in [('A02','mute'),('A03','mute'),('A01','open'),('B02','open')]:
    x=ld(f'postm12/{nm}.wav'); lb=bp(x,145,1); hb=sg.sosfilt(HP,x)
    rows=[]
    for s,p,t15 in events(nm):
        if (lab=='mute' and t15<120) or (lab=='open' and t15>=500):
            a=s; b=s+int(.1*sr)
            if b>len(x): continue
            r=lambda v:20*np.log10(np.sqrt(np.mean(v[a:b]**2))+1e-12)
            rows.append((r(x),r(lb),r(hb)))
    R=np.array(rows)
    print(nm,lab,len(R),'T %.1f LB %.1f HB %.1f LB-HB %.1f (p10 %.1f p90 %.1f) LB p10 %.1f p90 %.1f'%(np.median(R[:,0]),np.median(R[:,1]),np.median(R[:,2]),np.median(R[:,1]-R[:,2]),np.percentile(R[:,1]-R[:,2],10),np.percentile(R[:,1]-R[:,2],90),np.percentile(R[:,1],10),np.percentile(R[:,1],90)))
