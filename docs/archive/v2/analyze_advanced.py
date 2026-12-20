"""Delay statistics, gate curves, and modulation cross-correlation."""
from pathlib import Path
import sys,os,csv,math,statistics,ctypes,collections,array
D=Path(__file__).parent;R=D/'runs/2026-12-19-v2';M=R/'metrics';sys.path.insert(0,str(D.parent));os.environ['GOJIRA_FFT_LIB']='/tmp/gojira-analysis.dylib';import analyze as a
lib=ctypes.CDLL('/tmp/gojira-v2-lag.dylib');ptr=ctypes.POINTER(ctypes.c_float);lib.lag_series.argtypes=[ptr,ptr,ctypes.c_int,ptr,ptr];lib.lag_series.restype=ctypes.c_int

def pct(x,p):
 if not x:return ''
 x=sorted(x);return x[round((len(x)-1)*p)]
with (R/'plan.tsv').open() as f: plan={r['case']:r for r in csv.DictReader(f,delimiter='\t')}
with (M/'doubler-lag.csv').open('w',newline='') as f,(M/'doubler-summary.csv').open('w',newline='') as sf:
 w=csv.writer(f);w.writerow(['case','window_start_s','lag_ms','correlation']);sw=csv.writer(sf);sw.writerow(['case','valid_windows','total_windows','p05_ms','median_ms','p95_ms','median_abs_correlation'])
 for id,row in plan.items():
  if row['block']!='Doubler' or not row['input'].endswith('S7_noise.wav'):continue
  path=R/'raw/reference'/f'{id}.wav'
  if not path.exists():continue
  l,r=a.decode(path);n=min(len(l),len(r));d=(ctypes.c_float*(n//240))();c=(ctypes.c_float*(n//240))();lp=(ctypes.c_float*n).from_buffer(l);rp=(ctypes.c_float*n).from_buffer(r)
  count=lib.lag_series(lp,rp,n,d,c);valid=[]
  for i in range(count):
   w.writerow([id,1.05+i*.005,d[i],c[i]])
   if abs(c[i])>=.35:valid.append(d[i])
  sw.writerow([id,len(valid),count,pct(valid,.05),pct(valid,.5),pct(valid,.95),pct([abs(c[i]) for i in range(count)],.5)]);f.flush();sf.flush()
with (M/'gate-curve.csv').open('w',newline='') as f:
 w=csv.writer(f);w.writerow(['case','start_ms','end_ms','input_dbfs','output_dbfs','gain_db'])
 for id,row in plan.items():
  if row['block']!='Gate' or 'S6_' not in row['input']:continue
  out=R/'raw/reference'/f'{id}.wav';base=R/'raw/reference'/f'baseline_{Path(row["input"]).stem}.wav'
  if not out.exists() or not base.exists():continue
  l,_=a.decode(out);x,_=a.decode(base);n=min(len(l),len(x));win=240 if row['input'].endswith('_1000.wav') else 1200
  for i in range(0,n-win,win):
   v=a.rms(x[i:i+win]);y=a.rms(l[i:i+win]);w.writerow([id,i/48,(i+win)/48,a.db(v),a.db(y),a.db(y/v) if v>1e-8 else ''])
with (M/'tail-summary.csv').open('w',newline='') as f:
 w=csv.writer(f);w.writerow(['case','channel','strongest_peak_ms','peak_dbfs','end_rms_dbfs','RT60_T20_s','fit_r2','tail_floor_status'])
 for id,row in plan.items():
  if row['block'] not in ('Delay','Reverb','Shimmer') or not Path(row['input']).stem.startswith('S8'):continue
  out=R/'raw/reference'/f'{id}.wav'
  if not out.exists():continue
  l,r=a.decode(out)
  for ch,x in [('L',l),('R',r)]:
   i=48000;win=4800;energy=[sum(v*v for v in x[k:k+win]) for k in range(i,len(x),win)];total=sum(energy);curve=[];remaining=total
   for j,e in enumerate(energy):
    curve.append((j*.1,10*math.log10(max(remaining/max(total,1e-30),1e-30))));remaining=max(0,remaining-e)
   points=[(t,v) for t,v in curve if -25<=v<=-5];rt=r2='';status='insufficient decay'
   if len(points)>=3:
    tx=statistics.mean(t for t,v in points);vy=statistics.mean(v for t,v in points);den=sum((t-tx)**2 for t,v in points);slope=sum((t-tx)*(v-vy) for t,v in points)/max(den,1e-20);tot=sum((v-vy)**2 for t,v in points);r2=1-sum((v-vy-slope*(t-tx))**2 for t,v in points)/max(tot,1e-20)
    if slope<0 and r2>.95 and energy[-1]<max(energy)*1e-4:rt=-60/slope;status='fit valid'
   j=max(range(i,len(x)),key=lambda k:abs(x[k]));w.writerow([id,ch,(j-i)/48,a.db(x[j]),a.db(a.rms(x[-48000:])),rt,r2,status])
