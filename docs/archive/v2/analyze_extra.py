"""Analyze automation trajectories, channel routing and extra rate/tempo controls."""
from pathlib import Path
import sys,os,csv,math,subprocess,json,array,collections
D=Path(__file__).parent;R=D/'runs/2026-12-19-v2';M=R/'metrics';raw=R/'raw/reference';sys.path.insert(0,str(D.parent));os.environ['GOJIRA_FFT_LIB']='/tmp/gojira-analysis.dylib';import analyze as a
plans={}
for fname in ('extra-plan.tsv','stereo-plan.tsv'):
 with (R/fname).open() as f:
  for row in csv.DictReader(f,delimiter='\t'):plans[row['case']]=row
with (M/'automation.csv').open('w',newline='') as f,(M/'routing.csv').open('w',newline='') as rf,(M/'delay-controls.csv').open('w',newline='') as df,(M/'rates.csv').open('w',newline='') as ratef:
 w=csv.writer(f);w.writerow(['case','window_center_s','dominant_hz','shift_semitones','rms_dbfs','window_samples','fft_size']);rw=csv.writer(rf);rw.writerow(['case','peak_L_dbfs','peak_R_dbfs','stereo_correlation']);dw=csv.writer(df);dw.writerow(['case','channel','bpm','first_repeat_ms','peak_dbfs']);sw=csv.writer(ratef);sw.writerow(['case','actual_rate','input_hz','expected_hz','dominant_hz','cents'])
 for id,row in plans.items():
  p=raw/(id+'.wav')
  if not p.exists():continue
  if id.startswith('rate_'):
   info=json.loads(subprocess.check_output(['ffprobe','-v','error','-show_streams','-of','json',str(p)]))['streams'][0];sr=int(info['sample_rate']);data=array.array('f');data.frombytes(subprocess.check_output(['ffmpeg','-v','error','-i',str(p),'-f','f32le','-']));x=data[::2];sem=round(float(row['params'].split('=')[1])*24-12);n=65536;length=round(.9*sr)
   if length>n:n=131072
   win=[.5-.5*math.cos(2*math.pi*i/(length-1)) for i in range(length)]
   for j,hz in enumerate((41.2,55,61.74,73.42,82.41,110,147,220,440,880,1760,3520)):
    start=round((1+j*2+.3)*sr);z=a.fft([v*w for v,w in zip(x[start:start+length],win)]+[0.]*(n-length));power=[abs(v)**2 for v in z[:n//2]];k=max(range(2,len(power)-1),key=power.__getitem__);v=[math.log(max(power[i],1e-30)) for i in (k-1,k,k+1)];o=.5*(v[0]-v[2])/(v[0]-2*v[1]+v[2]) if v[0]-2*v[1]+v[2] else 0;h=(k+max(-.5,min(.5,o)))*sr/n;e=hz*2**(sem/12);sw.writerow([id,sr,hz,e,h,1200*math.log2(h/e)])
   continue
  l,r=a.decode(p)
  if id.startswith('auto_'):
   n=8192;length=4096;window=[.5-.5*math.cos(2*math.pi*i/(length-1)) for i in range(length)]
   for i in range(0,len(l)-length,960):
    x=l[i:i+length];rms=a.rms(x)
    if rms<1e-7:continue
    z=a.fft([v*w for v,w in zip(x,window)]+[0.]*(n-length));power=[abs(v)**2 for v in z[:n//2]];k=max(range(2,len(power)-1),key=power.__getitem__);v=[math.log(max(power[j],1e-30)) for j in (k-1,k,k+1)];off=.5*(v[0]-v[2])/(v[0]-2*v[1]+v[2]) if v[0]-2*v[1]+v[2] else 0;hz=(k+max(-.5,min(.5,off)))*48000/n;w.writerow([id,(i+length/2)/48000,hz,12*math.log2(hz/220),a.db(rms),length,n])
  if 'route_' in id or id.startswith('stereo_'):rw.writerow([id,a.db(max(map(abs,l))),a.db(max(map(abs,r))),a.correlation(l,r)])
  if id.startswith('delay_') or id.startswith('stereo_delay_'):
   for ch,x in [('L',l),('R',r)]:
    # Wet-only delay. Detect first peak above -60 dBFS after input impulse.
    start=48000+240;stop=min(len(x),48000+48000*4);first=next((k for k in range(start,stop) if abs(x[k])>.001),None)
    if first is not None:
     j=max(range(first,min(first+4800,stop)),key=lambda k:abs(x[k]));dw.writerow([id,ch,row.get('bpm',120),(j-48000)/48,a.db(x[j])])
    else:dw.writerow([id,ch,row.get('bpm',120),'',''])
