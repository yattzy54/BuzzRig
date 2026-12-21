# 04-tc09-f-cens: censoring check. For di slots: is Thall already cutting at slot start (startCut)? Compare pluck onset (rule from 04-tc09-f-grid, scan s-30..s+40) of startCut vs usable slots.
exec(open('../../gojira-measurements/v3/iterations/04-tc09-f-grid.py').read().split("path,evs=SER['di']")[0])
from gtrace import gtrace
path,evs=SER['di']; x=read_wav(path)[1][0]; Ef=smooth(np.abs(signal.sosfilt(sos,x)),0.5)
y0=thall(path,0,'di'); y1=thall(path,100,'di'); H=int(8*FS); grp={'startCut':[],'usable':[],'other':[]}
for n,s,e in evs:
    a0=max(0,s-96); b=min(s+3600,len(x)); g,en=gtrace(y0[a0:b],y1[a0:b],hop=12,win=48)
    t=(np.arange(len(g))*12+24-(s-a0))/FS; ok=(t>=0)&~np.isnan(g)&(en>1e-9)
    w0=s-int(38*FS); seg=db(Ef[w0:s+int(40*FS)]); on=np.nan
    for i in range(H,len(seg)):
        if seg[i]>-62 and seg[i]-seg[i-H:i].min()>=9: on=(i+w0-s)/FS; break
    if not ok.any(): grp['other'].append(on)
    elif g[ok][0]<0.8: grp['startCut'].append(on)
    else: grp['usable'].append(on)
for k,v in grp.items():
    v=np.array(v,float); print('%-9s N=%2d onset rel. slot start p25/50/75 = %s ms'%(k,len(v),np.round(np.nanpercentile(v,[25,50,75]),1) if len(v) else '-'))
