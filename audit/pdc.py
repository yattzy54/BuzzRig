import sys,pathlib,tempfile,subprocess
A=pathlib.Path(__file__).resolve().parent
D=A.parent/'docs/archive'
sys.path.insert(0,str(D))
import analyze
with tempfile.TemporaryDirectory() as tmp:
 for hq in [0,1]:
  for w,o in [(0,0),(1,0),(0,1),(1,1)]:
   out=tmp+'/x.wav'
   p=subprocess.run([str(A.parent/'build/buzzrig_render'),'--in',str(D/'v2/inputs/synthetic/S1.wav'),'--out',out,'--all-off']+sum([['--set',f'{i}={v}'] for i,v in dict(pitchHq=hq,pitchSecOn=1,wowOn=w,wowMix=0,octOn=o,octDry=100,oct1=0,oct2=0).items()],[]),check=True,capture_output=True)
   x=analyze.decode(out)[0]
   print(hq,w,o,max(range(len(x)),key=lambda i:abs(x[i]))-48000,p.stderr.decode().split(' ->')[0])
