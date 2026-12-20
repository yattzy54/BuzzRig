"""Incremental reference measurements and manifest for V2. Run during/after capture."""
from pathlib import Path
import csv, hashlib, json, math, os, re, subprocess, sys, time, collections, statistics
D=Path(__file__).parent;R=D/'runs/2026-12-19-v2';S=D/'inputs/synthetic'
sys.path.insert(0,str(D.parent)); os.environ.setdefault('GOJIRA_FFT_LIB','/tmp/gojira-analysis.dylib')
if not Path(os.environ['GOJIRA_FFT_LIB']).exists():os.environ.pop('GOJIRA_FFT_LIB')
import analyze as a
M=R/'metrics';M.mkdir(exist_ok=True)
segments=collections.defaultdict(list)
with (S/'segments.csv').open() as f:
 for row in csv.DictReader(f):segments[row['input']].append((int(row['start_sample']),int(row['end_sample']),row['description']))
def sha(path):
 h=hashlib.sha256()
 with path.open('rb') as f:
  for chunk in iter(lambda:f.read(1024*1024),b''):h.update(chunk)
 return h.hexdigest()
def writer(path,header):
 new=not path.exists(); f=path.open('a',newline='');w=csv.writer(f)
 if new:w.writerow(header)
 return f,w
files={}
for name,header in {
 'manifest':['case','input','input_sha256','output','output_sha256','rate','channels','codec','samples','peak_dbfs','rms_l_dbfs','rms_r_dbfs','correlation','side_mid_db','clipped_samples','nonfinite','status'],
 'segments':['case','channel','start_sample','end_sample','description','rms_dbfs','peak_dbfs','dominant_hz','residual_db','fundamental_dbfs','THD_db','H2_dBc','H3_dBc','H4_dBc','H5_dBc','H6_dBc','H7_dBc','H8_dBc','H9_dBc','H10_dBc'],
 'impulses':['case','channel','peak_ms','peak_dbfs','first_above_minus60_ms','rms_ending_dbfs'],
 'tail':['case','channel','start_ms','rms_dbfs','peak_dbfs'],
 'eq':['case','channel','hz','gain_db','phase_deg'],
 'settings':['case','index','formatted'],
}.items():files[name]=writer((R if name in ('manifest','settings') else M)/(name+'.csv'),header)
processed=set()
with (R/'manifest.csv').open() as f:
 for row in csv.DictReader(f):processed.add(row['case'])
input_hash={}; baseline_fft={}
def emit(key,row):files[key][1].writerow(row)
def measure(row):
 case=row['case'];src=Path(row['input']);out=R/'raw/reference'/(case+'.wav'); stem=src.stem
 if not out.exists():return False
 fmt=json.loads(subprocess.check_output(['ffprobe','-v','error','-show_streams','-of','json',str(out)]))['streams'][0]
 l,r=a.decode(out); finite=sum(not math.isfinite(x) for y in (l,r) for x in y);clipped=sum(abs(x)>=.999999 for y in (l,r) for x in y)
 peak=max(max(map(abs,l)),max(map(abs,r)));lr=a.correlation(l,r);side=a.rms([(x-y)/2 for x,y in zip(l,r)]);mid=a.rms([(x+y)/2 for x,y in zip(l,r)])
 if src not in input_hash:input_hash[src]=sha(src)
 for setting in row['settings'].split(';'):
  if '=' in setting:emit('settings',[case,*setting.split('=',1)])
 for channel,x in [('L',l),('R',r)]:
  for start,end,desc in segments.get(stem,[]):
   if 'silence' in desc or desc=='pause' or end-start<100:continue
   y=x[start:end]; fdom=residual=fund=thd='';hs=['']*9
   if desc.startswith('[') and len(y)>=a.N:
    match=re.match(r'\[([\d.]+)\] ',desc)
    t0=(start+int((end-start)*.25))/48000;t1=(end-240)/48000
    fdom,_,residual=a.peak_metrics(x,t0)
    if match:
     hz=float(match[1]);fund=a.amplitude(x,hz,t0,t1)
     if stem=='S3' and fund>1e-8:
      harmonic=[a.amplitude(x,hz*h,t0,t1) if hz*h<24000 else 0 for h in range(2,11)]
      thd=a.db(math.sqrt(sum(v*v for v in harmonic))/fund);hs=[a.db(v/fund) if hz*h<24000 else '' for h,v in enumerate(harmonic,2)]
     fund=a.db(fund)
   emit('segments',[case,channel,start,end,desc,a.db(a.rms(y)),a.db(max(map(abs,y))),fdom,residual,fund,thd,*hs])
  if stem.startswith('S1') or stem.startswith('S8') or case=='delay_free_400ms' or case.startswith('baseline_r'):
   t=.5 if case.startswith('baseline_r') or case=='delay_free_400ms' else 1
   i=round(t*48000);low=max(0,i-2400);hi=len(x) if stem.startswith('S8') or case=='delay_free_400ms' else min(len(x),i+24000)
   j=max(range(low,hi),key=lambda j:abs(x[j]));first=next((k for k in range(low,hi) if abs(x[k])>.001),None)
   emit('impulses',[case,channel,(j-i)/48,a.db(x[j]),(first-i)/48 if first is not None else '',a.db(a.rms(x[-48000:]))])
   if stem.startswith('S8') or case=='delay_free_400ms':
    for k in range(i,len(x),4800):y=x[k:k+4800];emit('tail',[case,channel,(k-i)/48,a.db(a.rms(y)),a.db(max(map(abs,y)))])
   if stem=='S1' and (case.startswith('eq_') or case=='baseline_S1'):
    n=32768;z=a.fft(x[i-2400:i-2400+n]);key=channel
    if case=='baseline_S1':baseline_fft[key]=z
    else:
     if key not in baseline_fft:
      bl,br=a.decode(R/'raw/reference/baseline_S1.wav');baseline_fft['L']=a.fft(bl[i-2400:i-2400+n]);baseline_fft['R']=a.fft(br[i-2400:i-2400+n])
     for m in range(121):
      hz=20*2**(m/12);k=round(hz*n/48000)
      if k>=n//2:break
      d=baseline_fft[key][k]
      if abs(d)>1e-12:
       ratio=z[k]/d;emit('eq',[case,channel,hz,a.db(abs(ratio)),math.degrees(math.atan2(ratio.imag,ratio.real))])
 emit('manifest',[case,str(src),input_hash[src],str(out.relative_to(R)),sha(out),fmt['sample_rate'],fmt['channels'],fmt['codec_name'],len(l),a.db(peak),a.db(a.rms(l)),a.db(a.rms(r)),lr,a.db(side/max(mid,1e-12)),clipped,finite,'ok' if int(fmt['sample_rate'])==48000 and int(fmt['channels'])==2 and not finite and peak>0 else 'inspect'])
 for f,w in files.values():f.flush()
 return True
while True:
 progress=0; observed=0
 for log in ('pilot.tsv','static.tsv'):
  path=R/log
  if not path.exists():continue
  with path.open() as f:
   for row in csv.DictReader(f,delimiter='\t'):
    if row['status']!='ok' or not row.get('settings'):continue
    observed+=1
    if row['case'] in processed:continue
    if measure(row):processed.add(row['case']);progress+=1
 print('measured',len(processed),'observed',observed,'new',progress,flush=True)
 if '--watch' not in sys.argv or observed>=473:break
 time.sleep(10)
