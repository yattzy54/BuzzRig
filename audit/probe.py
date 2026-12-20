from pathlib import Path
import sys,csv,subprocess,tempfile,math,os,re,ast,statistics
A=Path(__file__).resolve().parent
D=A.parent/'docs/archive'
R=D/'v2/runs/2026-12-19-v2'
tmp=tempfile.TemporaryDirectory()
lib=tmp.name+'/fft.dylib'
subprocess.run(['clang++','-std=c++17','-O3','-dynamiclib',str(D/'analysis_fft.cpp'),'-o',lib],check=True)
os.environ['GOJIRA_FFT_LIB']=lib
sys.path.insert(0,str(D))
import analyze as a
params={}
for p in sorted((D/'regression/runs').glob('*-confirm-*/results.csv')):
 for r in csv.DictReader(open(p)):params[r['case']]=r['params']
def measure(x,s):
 if s=='S1':
  z=a.fft(x[47000:47000+65536])
  for i in range(84):
   hz=65*2**(i/12)
   if hz<=8000:yield 'FR',hz,a.db(z[round(hz*65536/48000)])+18
 for r in csv.DictReader(open(D/'v2/inputs/synthetic/segments.csv')):
  if r['input']!=s or not r['description'].startswith('['):continue
  freqs=ast.literal_eval(r['description'].split(']')[0]+']')
  st,en=int(r['start_sample']),int(r['end_sample'])
  if s=='S3':
   f=freqs[0];u=(st+(en-st)*.25)/48000;v=(en-240)/48000
   fund=a.db(a.amplitude(x,f,u,v))
   yield 'RMS',r['description'],a.db(a.rms(x[st:en]))
   for h in range(2,6):
    if f*h<24000:yield 'H'+str(h),r['description'],a.db(a.amplitude(x,f*h,u,v))-fund
  if s=='S5' and len(freqs)==2:
   p,q=freqs;t=st/48000+.5
   fund=max(a.db(a.amplitude(x,f,t,t+3)) for f in freqs)
   for f in sorted({abs(p-q),p+q,abs(2*p-q),abs(2*q-p),2*p+q,2*q+p}):
    if f>0 and all(abs(f-y*h)>.25 for y in freqs for h in range(1,11)):yield 'IMD',str(st)+'/'+str(f),a.db(a.amplitude(x,f,t,t+3))-fund
with open(A/'curves.tsv','w') as o:
 print('block','case','metric','point','AU','BuzzRig','delta',sep='\t',file=o)
 for r in csv.DictReader(open(R/'verified-manifest.csv')):
  k=r['case'];s=Path(r['source']).stem;extra=[]
  if k.startswith('s3_pos'):
   b=k[-3:];par=params['cab_pos0_dist1_rst'];pos,dist=re.findall(r'[\d.]+',k[3:]);par=par.replace('MicPos=0','MicPos='+pos).replace('MicDist=1','MicDist='+dist);extra=['--cab-preset','A='+str(['cln','rst','hot'].index(b))]
  elif k in params and k.startswith(('pedal_','amp_')) and s in ['S3','S5'] and '_level_' not in k:
   b='OD' if k.startswith('pedal_17') else 'DRT' if k.startswith('pedal_21') else k[:5];par=params[k]
  else:continue
  out=tmp.name+'/out.wav'
  subprocess.run([str(A.parent/'build/buzzrig_render'),'--in',r['source'],'--out',out,'--all-off','--block','512']+extra+sum([['--set',v] for v in par.split(';')],[]),check=True,stdout=subprocess.DEVNULL)
  for (m,t,x),(_,_,y) in zip(measure(a.decode(R/r['output'])[0],s),measure(a.decode(out)[0],s)):
   print(b,k,m,t,round(x,4),round(y,4),round(y-x,4),sep='\t',file=o)
  o.flush()
