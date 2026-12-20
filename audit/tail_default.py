import csv,sys,subprocess,tempfile,pathlib
A=pathlib.Path(__file__).resolve().parent
D=A.parent/'docs/archive'
R=D/'v2/runs/2026-12-19-v2'
sys.path.insert(0,str(D))
import analyze as a
tmp=tempfile.TemporaryDirectory()
out=tmp.name+'/out.wav'
with open(A/'windows-default.tsv','w') as f:
 print('case','channel','ms','ref','candidate','delta',sep='\t',file=f)
 for k in sorted(set(r['case'] for r in csv.DictReader(open(R/'metrics/tail.csv')) if r['case'].startswith('reverb_') and '_repeat' not in r['case'] and '_133_' not in r['case'])):
  _,p,v=k.split('_');v=float(v)
  params=dict(revDark=1,postFxSecOn=1,revOn=1,revDecay=v*10 if p in ['0','1'] else 5,revMix=100,revShimmer=100 if p=='1' else 0,revLowCut=40*25**v if p=='136' else 40,revHighCut=1500*(16000/1500)**v if p=='137' else 16000)
  subprocess.run([str(A.parent/'build/buzzrig_render'),'--in',str(D/'v2/inputs/synthetic'/('S8_long.wav' if k in ('reverb_0_1','reverb_1_1') else 'S8.wav')),'--out',out,'--all-off']+sum([['--set',str(i)+'='+str(j)] for i,j in params.items()],[]),check=True)
  for ch,x,y in zip('LR',a.decode(R/('raw/reference/'+k+'.wav')),a.decode(out)):
   for i in range(min(len(x),len(y)-58)//4800-10):
    t=48000+i*4800
    u=a.db(a.rms(x[t:t+4800]));w=a.db(a.rms(y[t+58:t+4858]))
    print(k,ch,i*100,round(u,3),round(w,3),round(w-u,3),sep='\t',file=f)
  f.flush()
