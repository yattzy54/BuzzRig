"""Extract pitch voices and intermodulation lines, without assigning one pitch to chords."""
from pathlib import Path
import sys,os,csv,math,re,ast,collections
D=Path(__file__).parent;R=D/'runs/2026-12-19-v2';M=R/'metrics';sys.path.insert(0,str(D.parent));os.environ['GOJIRA_FFT_LIB']='/tmp/gojira-analysis.dylib';import analyze as a
with (R/'plan.tsv').open() as f: plan={r['case']:r for r in csv.DictReader(f,delimiter='\t')}
with (M/'segments.csv').open() as f: segments=list(csv.DictReader(f))
with (M/'wow-curve.csv').open('w',newline='') as f:
 w=csv.writer(f);w.writerow(['case','mode','pedal_percent','mix_percent','channel','input_hz','dominant_hz','shift_semitones','rms_dbfs'])
 for r in segments:
  if not r['case'].startswith('wow_') or not r['dominant_hz']:continue
  params=dict((int(i),float(v)) for i,v in (p.split('=') for p in plan[r['case']]['params'].split(';')));hz=float(re.match(r'\[([\d.]+)\]',r['description'])[1]);out=float(r['dominant_hz']);w.writerow([r['case'],params[11]*2,params[9]*100,params[10]*100,r['channel'],hz,out,12*math.log2(out/hz) if out>0 else '',r['rms_dbfs']])
with (M/'oct-voices.csv').open('w',newline='') as f:
 w=csv.writer(f);w.writerow(['case','channel','input_hz','direct_dbfs','oct1_dbfs','oct2_dbfs'])
 for id,row in plan.items():
  if row['block']!='OCT' or not row['input'].endswith('S2_-18.wav'):continue
  out=R/'raw/reference'/f'{id}.wav'
  if not out.exists():continue
  l,r=a.decode(out)
  for ch,x in [('L',l),('R',r)]:
   for i,hz in enumerate((41.2,55,61.74,73.42,82.41,110,147,220,440,880,1760,3520)):
    t=1+i*2+.3;w.writerow([id,ch,hz,*[a.db(a.amplitude(x,hz*factor,t,t+1)) for factor in (1,.5,.25)]])
with (M/'intermodulation.csv').open('w',newline='') as f:
 w=csv.writer(f);w.writerow(['case','channel','start_sample','input_pair','line_hz','amplitude_dbfs','relative_to_strongest_fundamental_db'])
 for id,row in plan.items():
  if not row['input'].endswith('S5.wav') or row['block'] not in ('OD','DRT'):continue
  out=R/'raw/reference'/f'{id}.wav'
  if not out.exists():continue
  l,r=a.decode(out)
  for seg in segments:
   if seg['case']!=id or seg['channel']!='L':continue
   match=re.match(r'(\[.*\]) ',seg['description']);freqs=ast.literal_eval(match[1]) if match else []
   if len(freqs)!=2:continue
   p,q=freqs;t=int(seg['start_sample'])/48000+.5;end=t+3
   line_set={abs(p-q),p+q,abs(2*p-q),abs(2*q-p),2*p+q,2*q+p};line_set={v for v in line_set if v>0 and all(abs(v-f*h)>.25 for f in freqs for h in range(1,11))}
   for ch,x in [('L',l),('R',r)]:
    fund=max(a.amplitude(x,p,t,end),a.amplitude(x,q,t,end))
    for hz in sorted(line_set):
     v=a.amplitude(x,hz,t,end);w.writerow([id,ch,seg['start_sample'],f'{p}+{q}',hz,a.db(v),a.db(v/max(fund,1e-12))])
