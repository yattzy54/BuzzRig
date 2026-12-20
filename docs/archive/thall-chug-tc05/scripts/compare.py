"""Run in thall-chug-tc05 after capture.py. Argument: final buzzrig_render."""
import csv, subprocess as sp, sys, tempfile, math
from pathlib import Path
from statistics import median

def rows(path):
    with open(path) as f:
        return list(csv.DictReader(f))

slots=rows('inputs/chug_slots.csv')
cols=['fund_db','f_over_h2_db','e40_120_db']
levels=[0,25,50,75,100]
def measure(renderer,chain):
    with tempfile.TemporaryDirectory() as td:
        wav=Path(td)/'render.wav'
        for hq,mode in enumerate(['live','hq'] if chain else ['all']):
            for st in ([0,-4,-7,-10,-12] if chain else [0]):
                table=Path(td)/'slots.csv'
                if chain:
                    sel=[r for r in slots if r['mode']==mode and int(r['st'])==st]
                    table.write_text('slot,start_s,f0\n'+''.join(f"{r['slot']},{3*i},{r['f0']}\n" for i,r in enumerate(sel)))
                else:
                    table=Path('inputs/chug_slots.csv')
                for c in levels:
                    name=f'chain_{mode}_{st}' if chain else 'final'
                    src='inputs/tc05_src_E2.wav' if chain else 'inputs/tc05_chug_in.wav'
                    sp.run([renderer,'--all-off','--in',src,'--out',wav,'--compensate-latency','--tail-sec','0.2',
                            '--set',f'transpose={st}','--set',f'pitchHq={hq}','--set',f'chug={c}','--quiet'],check=True)
                    with open(f'raw/{name}_{c}.csv','w') as f:
                        sp.run(['scripts/slotan',wav,table],stdout=f,check=True)

def delta(pattern,c):
    def load(level):
        return {r['slot']:r for r in rows('raw/'+pattern.format(level)+'.csv')}
    base=({r['slot']:r for r in rows('raw/bz_chugonly_c0.csv')}
          if pattern.startswith(('fixed','frequency','depth')) else load(0))
    assert all(float(r['fund_db'])>-60 for r in base.values())
    return {k:[round(float(r[m])-float(base[k][m]),4) for m in cols] for k,r in load(c).items()}

if len(sys.argv)>1:
    measure(sys.argv[1],False)
    measure(sys.argv[1],True)
with open('comparison.csv','w') as f:
    out=csv.writer(f)
    out.writerow(list(slots[0])+['frequency','chug','variant']+[p+m for p in ['thall_d_','buzz_d_','error_'] for m in cols])
    for freq in [.5,0,1]:
        for variant in ['before','fixed','frequency','depth','final','chain']:
            errs=[]
            for c in (levels if freq==.5 else [0,50,100]):
                ref=delta('thall_'+str(freq)+'_{}',c)
                if variant=='chain':
                    bz={}
                    for mode in ['live','hq']:
                        for st in [0,-4,-7,-10,-12]:
                            bz.update(delta(f'chain_{mode}_{st}_'+'{}',c))
                elif variant=='before' or (not c and variant!='final'):
                    bz=delta('bz_chugonly_c{}',c)
                else:
                    bz=delta(variant+'_{}',c)
                assert len(bz)==(20 if variant=='chain' else 30)
                for r in slots:
                    key=r['slot']
                    if key not in bz: continue
                    d=[round(a-b,4) for a,b in zip(bz[key],ref[key])]
                    assert all(map(math.isfinite,d))
                    out.writerow(list(r.values())+[freq,c,variant]+ref[key]+bz[key]+d)
                    if c: errs.append(abs(d[0]))
            print(freq,variant,median(errs),max(errs),sum(v>2 for v in errs))

