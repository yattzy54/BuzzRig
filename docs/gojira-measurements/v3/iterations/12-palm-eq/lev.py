from common import *
HP=sg.butter(2,600,'hp',fs=sr,output='sos')
def env(v,tau=0.008):
    a=1-np.exp(-1/(tau*sr)); return 10*np.log10(sg.lfilter([a],[1,-(1-a)],v**2)+1e-14)
for src in ['dyn0','dynm12']:
    x=ld(f'{src}/DYN.wav'); L=env(bp(x,145,1)); H=env(sg.sosfilt(HP,x))
    for nm,(a,b) in {'chord':(7.05,9.5),'palm':(10.0,12.0)}.items():
        l=L[int(a*sr):int(b*sr)]; h=H[int(a*sr):int(b*sr)]
        print(src,nm,'LB lvl p50/p90/max %.1f %.1f %.1f'%(np.percentile(l,50),np.percentile(l,90),l.max()),' ratio p50/p90 %.1f %.1f'%tuple(np.percentile(l-h,[50,90])))
