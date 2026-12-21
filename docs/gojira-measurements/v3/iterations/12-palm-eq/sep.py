from common import *
HP=sg.butter(2,600,'hp',fs=sr,output='sos')
def feats(nm,src='postm12'):
    x=ld(f'{src}/{nm}.wav'); lb=bp(x,145,1); hb=sg.sosfilt(HP,x)
    out=[]
    for s,p,t15 in events(nm):
        r=lambda v,a,b:10*np.log10(np.mean(v[s+int(a*sr):s+int(b*sr)]**2)+1e-14)
        if s+int(.3*sr)>len(x): continue
        out.append((t15, r(lb,.02,.06)-r(hb,.02,.06), r(lb,.06,.12)-r(hb,.06,.12), r(lb,.02,.12), r(lb,.2,.3)-r(lb,.02,.06), r(x,0,.01)-r(x,.02,.12)))
    return np.array(out)
for nm in ['A02','A03']:
    F=feats(nm); m=F[:,0]<120; o=F[:,0]>=500
    names=['ratio20-60','ratio60-120','LBlev','LB decay 200-300 vs 20-60','attack crest']
    print(nm,'mute n',m.sum(),'open n',o.sum())
    for i,n in enumerate(names,1):
        a,b=F[m,i],F[o,i]
        print('  %-28s mute med %6.1f [%6.1f..%6.1f]  open med %6.1f [%6.1f..%6.1f]'%(n,np.median(a),np.percentile(a,10),np.percentile(a,90),np.median(b),np.percentile(b,10),np.percentile(b,90)))
