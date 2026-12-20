"""Investigate worst static gain points with formant and chug controls."""
from pathlib import Path
import sys,os,csv,subprocess,hashlib,math
D=Path(__file__).parent;R=D/'runs/2026-12-19-v2';M=R/'metrics';sys.path.insert(0,str(D.parent));os.environ['GOJIRA_FFT_LIB']='/tmp/gojira-analysis.dylib';import analyze as a
cli=D.parents[2]/'build/pitch_cli';C=R/'raw/candidate'
with (M/'transpose-comparison.csv').open() as f: rows=list(csv.DictReader(f))
with (R/'plan.tsv').open() as f: plan={r['case']:r for r in csv.DictReader(f,delimiter='\t')}
with (M/'transpose-worst-controls.csv').open('w',newline='') as f:
 w=csv.writer(f);w.writerow(['case','mode','input_hz','formant','chug','reference_rms_dbfs','candidate_rms_dbfs','delta_db'])
 for mode in ('tight','balanced','ultra'):
  worst=max((r for r in rows if r['mode']==mode),key=lambda r:abs(float(r['delta_db'])))
  for case in dict.fromkeys((worst['case'],'tr_-12')):
   src=Path(plan[case]['input']);converted=Path('/tmp')/('gojira-v2-'+hashlib.sha256(str(src).encode()).hexdigest()[:16]+'.wav');sem=round(float(plan[case]['params'].split('=')[1])*24-12)
   l,_=a.decode(R/'raw/reference'/f'{case}.wav')
   for formant,chug in ((0,0),(100,0),(65,1)):
    out=C/f'{case}_{mode}_f{formant}_chug{chug}.wav';subprocess.run([str(cli),str(converted),str(out),str(sem),mode,str(formant),'100',str(chug)],check=True,capture_output=True);x,_=a.decode(out)
    for i,hz in enumerate((41.2,55,61.74,73.42,82.41,110,147,220,440,880,1760,3520)):
     t=1+i*2+.3;ref=a.db(a.rms(a.segment(l,t,t+1)));can=a.db(a.rms(a.segment(x,t,t+1)));w.writerow([case,mode,hz,formant,chug,ref,can,can-ref])
