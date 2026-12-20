"""Compare TC-05 F0 deltas on saved Transpose results and the complete chain."""
import csv
import subprocess as sp
import sys
import tempfile
from pathlib import Path
from statistics import median

base=Path(__file__).resolve().parent
previous=base.parent/'thall-chug-tc05'
output=Path(sys.argv[2]) if len(sys.argv)>2 else base
renderer=Path(sys.argv[1]).resolve()
slots=list(csv.DictReader(open(previous/'inputs/chug_slots.csv')))
levels=(0,25,50,75,100)

def read(path):
    return {r['slot']:float(r['fund_db']) for r in csv.DictReader(open(path))}

ref={c:read(previous/f'raw/thall_0.5_{c}.csv') for c in levels}
with tempfile.TemporaryDirectory() as tmp,open(output/'low-notes.csv','w') as f:
    tmp=Path(tmp); out=csv.writer(f)
    out.writerow(['chain','slot','mode','st','level','chug','thall_delta','buzz_delta','error'])
    for mode,st in [('isolated',0)]+[(m,s) for m in ('live','hq') for s in (0,-4,-7,-10,-12)]:
        selected=slots if mode=='isolated' else [r for r in slots if r['mode']==mode and int(r['st'])==st]
        table=tmp/'slots.csv'
        table.write_text('slot,start_s,f0\n'+''.join(f"{r['slot']},{r['start_s'] if mode=='isolated' else 3*i},{r['f0']}\n" for i,r in enumerate(selected)))
        src=previous/'inputs'/('tc05_chug_in.wav' if mode=='isolated' else 'tc05_src_E2.wav')
        for c in levels:
            dst=tmp/'out.wav'; stats=tmp/'stats.csv'
            sp.run([renderer,'--all-off','--in',src,'--out',dst,'--compensate-latency','--tail-sec','0.2','--set',f'transpose={st}','--set',f'pitchHq={int(mode=="hq")}','--set',f'chug={c}','--quiet'],check=True)
            with open(stats,'w') as sf: sp.run([previous/'scripts/slotan',dst,table],stdout=sf,check=True)
            vals=read(stats)
            if c==0: dry=vals; continue
            for r in selected:
                k=r['slot']; a=ref[c][k]-ref[0][k]; b=vals[k]-dry[k]
                out.writerow([mode!='isolated',k,r['mode'],r['st'],r['level'],c,a,b,b-a])
for chain in ('True','False'):
    vals=[abs(float(r['error'])) for r in csv.DictReader(open(output/'low-notes.csv')) if r['chain']==chain]
    print(chain,len(vals),median(vals),max(vals),sum(v>2 for v in vals))
