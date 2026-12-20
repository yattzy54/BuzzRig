"""One-second spectral estimate for low S2 frequencies (separate from Stage 1 16384 FFT)."""
from pathlib import Path
import sys,os,csv,math,collections
D=Path(__file__).parent;R=D/'runs/2026-12-19-v2';M=R/'metrics';sys.path.insert(0,str(D.parent));os.environ['GOJIRA_FFT_LIB']='/tmp/gojira-analysis.dylib';import analyze as a
N=65536;L=48000;win=[.5-.5*math.cos(2*math.pi*i/(L-1)) for i in range(L)]
def metric(x,start):
 s=x[round(start*48000):round(start*48000)+L];z=a.fft([v*w for v,w in zip(s,win)]+[0.]*(N-len(s)));p=[abs(v)**2 for v in z[:N//2]];k=max(range(2,len(p)-1),key=p.__getitem__);v=[math.log(max(p[j],1e-30)) for j in (k-1,k,k+1)];off=.5*(v[0]-v[2])/(v[0]-2*v[1]+v[2]) if v[0]-2*v[1]+v[2] else 0;return (k+off)*48000/N
with (M/'transpose-comparison.csv').open() as f: rows=list(csv.DictReader(f))
groups=collections.defaultdict(list)
for r in rows:
 if float(r['input_hz'])<=147:groups[(r['case'],r['mode'])].append(r)
refs={}
with (M/'transpose-low-frequency.csv').open('w',newline='') as f:
 w=csv.writer(f);w.writerow(['case','mode','input_hz','expected_hz','reference_peak_hz','candidate_peak_hz','reference_cents','candidate_cents','window_samples','fft_size'])
 for (case,mode),group in groups.items():
  x,_=a.decode(R/'raw/candidate'/f'{case}_{mode}_f65.wav')
  if case not in refs:
   l,_=a.decode(R/'raw/reference'/f'{case}.wav');refs[case]={float(r['input_hz']):metric(l,1+2*i+.3) for i,r in enumerate(group)}
  for i,r in enumerate(group):
   hz=float(r['input_hz']);e=float(r['expected_hz']);rf=refs[case][hz];cf=metric(x,1+2*i+.3);w.writerow([case,mode,hz,e,rf,cf,1200*math.log2(rf/e),1200*math.log2(cf/e),L,N])
