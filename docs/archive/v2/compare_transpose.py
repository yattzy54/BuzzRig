"""Run current pitch_cli on V2 Transpose stimuli and A DI, preserving outputs."""
from pathlib import Path
import sys,os,csv,subprocess,struct,array,math,hashlib,time
D=Path(__file__).parent;R=D/'runs/2026-12-19-v2';S=D/'inputs/synthetic'
sys.path.insert(0,str(D.parent));os.environ['GOJIRA_FFT_LIB']='/tmp/gojira-analysis.dylib';import analyze as a
cli=D.parents[2]/'build/pitch_cli'; C=R/'raw/candidate'; C.mkdir(exist_ok=True)
M=R/'metrics';M.mkdir(exist_ok=True)
with (R/'plan.tsv').open() as f: plan=list(csv.DictReader(f,delimiter='\t'))
def float_wav(src,dest):
 raw=subprocess.check_output(['ffmpeg','-v','error','-i',str(src),'-ar','48000','-ac','2','-f','f32le','-'])
 with dest.open('wb') as f:f.write(struct.pack('<4sI4s4sIHHIIHH4sI',b'RIFF',36+len(raw),b'WAVE',b'fmt ',16,3,2,48000,384000,8,32,b'data',len(raw)));f.write(raw)
 return dest
inputs={}
with (M/'transpose-comparison.csv').open('w',newline='') as f,(M/'di-comparison.csv').open('w',newline='') as df:
 w=csv.writer(f); w.writerow(['case','mode','formant','chug','input_hz','expected_hz','reference_peak_hz','candidate_peak_hz','reference_cents','candidate_cents','reference_rms_dbfs','candidate_rms_dbfs','delta_db','reference_residual_db','candidate_residual_db'])
 dw=csv.writer(df);dw.writerow(['case','mode','start_s','end_s','reference_rms_dbfs','candidate_rms_dbfs','delta_db'])
 for row in plan:
  if row['block']!='Transpose':continue
  case=row['case'];src=Path(row['input']);ref=R/'raw/reference'/f'{case}.wav'
  if not ref.exists():
   print('waiting for',case,flush=True)
   while not ref.exists():time.sleep(5)
  if src not in inputs:
   x=Path('/tmp')/('gojira-v2-'+hashlib.sha256(str(src).encode()).hexdigest()[:16]+'.wav');inputs[src]=float_wav(src,x)
  sem=round(float(row['params'].split('=')[1])*24-12); l,_=a.decode(ref)
  for mode in ('tight','balanced','ultra'):
   out=C/f'{case}_{mode}_f65.wav'
   if not out.exists():subprocess.run([str(cli),str(inputs[src]),str(out),str(sem),mode,'65','100','0'],check=True,capture_output=True)
   x,_=a.decode(out)
   if src.stem.startswith('S2_'):
    for i,hz in enumerate((41.2,55,61.74,73.42,82.41,110,147,220,440,880,1760,3520)):
     start=1+i*2+.3;expected=hz*2**(sem/12);rf,_,rr=a.peak_metrics(l,start);cf,_,cr=a.peak_metrics(x,start)
     r=a.db(a.rms(a.segment(l,start,start+1))); c=a.db(a.rms(a.segment(x,start,start+1)))
     w.writerow([case,mode,65,0,hz,expected,rf,cf,1200*math.log2(rf/expected) if rf>0 else '',1200*math.log2(cf/expected) if cf>0 else '',r,c,c-r,rr,cr]);f.flush()
   else:
    for start in range(0,min(len(l),len(x))//48000):
     r=a.db(a.rms(a.segment(l,start,start+1)));c=a.db(a.rms(a.segment(x,start,start+1)));dw.writerow([case,mode,start,start+1,r,c,c-r]);df.flush()
  print('compared',case,flush=True)
