"""Generate and index the static V2 measurement matrix at 48 kHz."""
from pathlib import Path
import array, csv, math, random, wave, hashlib
D=Path(__file__).parent
S=D/'inputs/synthetic'; R=D/'runs/2026-12-19-v2'; SR=48000
S.mkdir(parents=True,exist_ok=True)
segments=[]
def db(v): return 10**(v/20)
def silence(t): return array.array('i',[0])*round(t*SR)
def tone(freqs,level,t,fade=.005):
 n=round(t*SR);fs=round(fade*SR);level=db(level)*2147483647/len(freqs)
 return array.array('i',(round(level*sum(math.sin(2*math.pi*f*i/SR) for f in freqs)*(min(1,(1-math.cos(math.pi*min(i,n-1-i)/fs))/2) if fs and min(i,n-1-i)<fs else 1)) for i in range(n)))
def save(name, parts):
 path=S/(name+'.wav'); position=0;x=array.array('i')
 for data,desc in parts:
  segments.append((name,position,position+len(data),desc));position+=len(data);x.extend(data)
 stereo=array.array('i',[0])*(2*len(x));stereo[::2]=x;stereo[1::2]=x
 with wave.open(str(path),'wb') as w:w.setparams((2,4,SR,0,'NONE','not compressed'));w.writeframes(stereo.tobytes())
 return path

def tones(name,seq):return save(name,[(silence(1),'silence')]+[(a,d) for freqs,lev,t,gap in seq for a,d in ((tone(freqs,lev,t),f'{freqs} {lev} dBFS'),(silence(gap),'pause'))]+[(silence(2),'silence')])
freq=[41.2,55,61.74,73.42,82.41,110,147,220,440,880,1760,3520]
for lev in (-36,-18,-6):tones(f'S2_{lev}',[([f],lev,1.5,.5) for f in freq])
tones('S2_wow',[([f],-18,1.5,.5) for f in (110,220,440)])
tones('S3',[([f],lev,1,.5) for f in (55,110,220,1000,4000) for lev in (-60,-48,-36,-30,-24,-18,-12,-9,-6,-3)])
for lev in (-36,-18,-6):
 n=12*SR; k=math.log(1000)/12; amp=db(lev)*2147483647
 sweep=array.array('i',(round(amp*math.sin(2*math.pi*20*math.expm1(k*i/SR)/k)*min(1,i/240,(n-1-i)/240)) for i in range(n)))
 save(f'S4_{lev}',[(silence(1),'silence'),(sweep,f'log sweep 20-20000Hz {lev}dBFS'),(silence(2),'silence')])
tones('S5',[(p,lev,4,.5) for lev in (-24,-12,-6) for p in ([82,123],[110,147],[997,1213],[55,83,137,211,347,563])])
for threshold in (-72,-60,-48,-36,-24):
 for f in ((82,220,1000) if threshold==-60 else (220,)):
  levels=list(range(threshold-15,threshold+16))+list(range(threshold+14,threshold-16,-1));parts=[(silence(1),'silence')];sample=0
  for lev in levels+[threshold-15,threshold+12]*3:
   dur=.25 if sample<len(levels)*12000 else 1.;n=round(dur*SR);amp=db(lev)*2147483647
   data=array.array('i',(round(amp*math.sin(2*math.pi*f*(sample+i)/SR)) for i in range(n)));sample+=n;parts.append((data,f'{f}Hz {lev}dBFS'))
  for gap in (.005,.02,.05,.1,.25,.5):parts.extend([(tone([f],threshold+12,1,0),'open'),(tone([f],threshold-15,gap,0),'pause')])
  parts.append((silence(2),'silence'));save(f'S6_{threshold}_{f}',parts)
for name,lev,tail in [('S1',-18,2),('S1_high',-6,2),('S8',-12,60),('S8_long',-36,120)]:save(name,[(silence(1),'silence'),(array.array('i',[round(db(lev)*2147483647)]),f'impulse {lev}dBFS'),(silence(tail),'silence')])
rng=random.Random(571);amp=db(-18)*2147483647
save('S7_noise',[(silence(1),'silence'),(array.array('i',(round(rng.uniform(-amp,amp)) for _ in range(120*SR))),'white noise seed 571 -18dBFS'),(silence(2),'silence')])
save('S7_tone',[(silence(1),'silence'),(tone([997],-18,120),'997Hz -18dBFS'),(silence(2),'silence')])
save('S8_shimmer',[(silence(1),'silence'),(tone([220],-18,1),'220Hz'),(silence(60),'silence')])
with (S/'segments.csv').open('w',newline='') as f:w=csv.writer(f);w.writerow(['input','start_sample','end_sample','description']);w.writerows(segments)
rows=[];seen=set()
def add(id,block,inp,changes,repeat=1):
 path=S/(inp+'.wav') if isinstance(inp,str) else inp
 key=(str(path),tuple(sorted(changes.items())),repeat)
 if key in seen:return
 seen.add(key);rows.append([id,block,str(path.resolve()),';'.join(f'{i}={v:.9g}' for i,v in sorted(changes.items())),repeat])
G=(0,.25,.5,.75,1)
for name in sorted(S.glob('*.wav')):add('baseline_'+name.stem,'baseline',name,{})
for st in range(-12,13):add(f'tr_{st:+03d}','Transpose','S2_-18',{4:(st+12)/24})
for st in (-12,-5,7):
 for lev in (-36,-6):add(f'tr_{st:+03d}_{lev}','Transpose',f'S2_{lev}',{4:(st+12)/24})
for st in (-12,-5,7):add(f'tr_{st:+03d}_S5','Transpose','S5',{4:(st+12)/24})
for mode in range(3):
 for p in range(21):add(f'wow_{mode}_{p*5:03d}','WOW','S2_wow',{7:1,8:1,9:p/20,10:1,11:mode/2})
 for mix in G:add(f'wow_{mode}_mix_{mix}','WOW','S2_wow',{7:1,8:1,9:.75,10:mix,11:mode/2})
for voice in (13,14,15):
 for v in G:add(f'oct_{voice}_{v}','OCT','S2_-18',{7:1,12:1,13:0,14:0,15:0,voice:v})
for i,t in enumerate((-72,-60,-48,-36,-24)):
 for f in ((82,220,1000) if t==-60 else (220,)):add(f'gate_{t}_{f}','Gate',f'S6_{t}_{f}',{2:1,3:(t+90)/80})
for ms in (3,6,9,12,16,20):add(f'doubler_{ms}','Doubler','S7_noise',{5:1,6:(ms-3)/17})
for v in G:add(f'phaser_{v}','Phaser','S7_noise',{16:1,25:1,26:v})
for i in (28,29,30,31):
 for v in G:
  for inp in ('S7_noise','S7_tone'):add(f'chorus_{i}_{v}_{inp}','Chorus',inp,{16:1,27:1,28:.5,29:.5,30:.5,31:1,i:v})
for a,b in ((17,18),(21,22)):
 for dist in (0,.5,1):
  for toneval in (0,.5,1):add(f'pedal_{a}_{dist}_{toneval}','OD' if a==17 else 'DRT','S3',{16:1,a:1,b:dist,b+1:.5,b+2:toneval})
  for inp in ('S4_-18','S5'):add(f'pedal_{a}_{dist}_{inp}','OD' if a==17 else 'DRT',inp,{16:1,a:1,b:dist,b+1:.5,b+2:.5})
 for dist in (.25,.75):
  for level in G:add(f'pedal_{a}_{dist}_level_{level}','OD' if a==17 else 'DRT','S3',{16:1,a:1,b:dist,b+1:level,b+2:.5})
eq={34:1,83:1,108:1,**{i:.5 for i in range(109,118)},118:0,119:1}
add('eq_flat','EQ','S1',eq)
for i in range(109,118):
 for d in (-12,-6,-3,3,6,12):add(f'eq_{i}_{d:+03d}','EQ','S1',{**eq,i:(d+12)/24})
for i in (118,119):
 for v in G:add(f'eq_{i}_{v}','EQ','S1',{**eq,i:v})
dly={120:1,121:1,122:1,123:.5,124:.5,125:.295781821,127:0,128:0,130:0,131:0}
for i in (122,123,124,127,128):
 for v in G:add(f'delay_{i}_{v}','Delay','S8_long' if i==123 and v==1 else 'S8',{**dly,123:0 if i==122 else .5,i:v})
for v in (0,1):add(f'delay_pingpong_{v}','Delay','S8',{**dly,131:v})
rev={120:1,132:1,133:1,134:0,135:.5,136:0,137:1}
for sh in (0,1):
 for v in G:add(f'reverb_{sh}_{v}','Shimmer' if sh else 'Reverb','S8_long' if v==1 else 'S8',{**rev,134:sh,135:v})
for i in (133,136,137):
 for v in G:add(f'reverb_{i}_{v}','Reverb','S8',{**rev,i:v})
for v in G:add(f'shimmer_220_{v}','Shimmer','S8_shimmer',{**rev,134:1,135:v})
for id,block,inp,params,rep in list(rows):
 if block in ('Doubler','Phaser','Chorus') and ('_0.5' in id or id=='doubler_6'):
  for r in (2,3):add(id+f'_r{r}',block,Path(inp),dict((int(i),float(v)) for i,v in (p.split('=') for p in params.split(';'))),r)
with (R/'plan.tsv').open('w') as f:w=csv.writer(f,delimiter='\t');w.writerow(['case','block','input','params','repeat']);w.writerows(rows)
print(len(rows),'cases')
