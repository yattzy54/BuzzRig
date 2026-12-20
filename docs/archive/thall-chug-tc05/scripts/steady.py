"""Compare stable low tones with TC-02 REAPER renders, mid Frequency."""
import csv,math,subprocess as sp,sys,tempfile
from pathlib import Path
from wavio import read_wav

tc=Path('../thall-chug')
with open(tc/'inputs/segments.csv') as f:
    tones=[r for r in csv.DictReader(f) if r['type']=='tone' and float(r['freq_hz'])<83]

def measure(path):
    sr,(x,*_)=read_wav(path)
    assert sr==48000
    def fund(r):
        a,b=int(r['start_sample'])+14400,int(r['end_sample'])-2400
        omega=2*math.pi*float(r['freq_hz'])/sr
        y=[v*(1-math.cos(2*math.pi*i/(b-a))) for i,v in enumerate(x[a:b])]
        return 20*math.log10(2*math.hypot(*(sum(v*fn(i*omega) for i,v in enumerate(y))
                                      for fn in (math.cos,math.sin)))/len(y))
    return [fund(r) for r in tones]

with tempfile.TemporaryDirectory() as td,open('steady.csv','w') as f:
    out=csv.writer(f)
    out.writerow(['hz','peak_dbfs','chug','thall_delta','buzz_delta','error_db'])
    for c in [0,25,50,75,100]:
        wav=Path(td)/'tone.wav'
        sp.run([sys.argv[1],'--all-off','--in',tc/'inputs/tc02_tones.wav','--out',wav,
                '--set',f'chug={c}','--compensate-latency','--quiet'],check=True)
        a,b=measure(tc/f'raw/thall_fmid_chug{c:03d}_tones_p1.wav'),measure(wav)
        if c==0: ra,rb=a,b
        for i,r in enumerate(tones):
            da,db=a[i]-ra[i],b[i]-rb[i]
            out.writerow([r['freq_hz'],r['level_dbfs'],c,round(da,4),round(db,4),round(db-da,4)])

