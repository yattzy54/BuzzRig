"""Prepare mono automation, routing, chain and rate control cases."""
from pathlib import Path
import array,csv,math,wave,subprocess
D=Path(__file__).parent;S=D/'inputs/synthetic';R=D/'runs/2026-12-19-v2';SR=48000

def wav(name,data,rate=SR):
 p=S/(name+'.wav'); x=array.array('i',data)
 with wave.open(str(p),'wb') as w:w.setparams((2,4,rate,0,'NONE','not compressed'));w.writeframes(x.tobytes())
 return p
for kind,lr in [('L',(1,0)),('R',(0,1)),('LR',(1,1)),('anti',(1,-1))]:
 data=array.array('i',[0])*(4*SR*2);amp=round(10**(-18/20)*2147483647);data[SR*2]=lr[0]*amp;data[SR*2+1]=lr[1]*amp
 wav(f'S1_{kind}',data)
for dur in (20,24):
 data=array.array('i',[0])*(dur*SR*2)
 for i in range(SR,(dur-2)*SR):
  x=round(10**(-18/20)*2147483647*math.sin(2*math.pi*220*i/SR));data[i*2]=data[i*2+1]=x
 wav(f'S9_{dur}',data)
rows=[]
def add(id,block,inp,changes,rate=48000,bpm=120,automation=''):
 path=S/(inp+'.wav') if isinstance(inp,str) else inp
 rows.append([id,block,str(path.resolve()),';'.join(f'{i}={v:.9g}' for i,v in sorted(changes.items())),1,rate,bpm,automation])
for k in ('L','R','LR','anti'):add(f'mono_route_{k}','routing',f'S1_{k}',{})
# Dynamic pitch pilot: static holds at zero, midpoint and maximum, then sweeps.
for mode in range(3):
 for dur in (.1,.5,2,8):
  pts=f'9|0,0,0;2,0,0;{2+dur},1,0;{2+2*dur},0,0;{4+2*dur},0,0'
  add(f'auto_wow_{mode}_{dur}','WOW','S9_24',{7:1,8:1,9:0,10:1,11:mode/2},automation=pts)
 add(f'auto_wow_holds_{mode}','WOW','S9_20',{7:1,8:1,9:0,10:1,11:mode/2},automation='9|0,0,1;2,0.25,1;5,0.5,1;8,0.75,1;11,1,1;14,0,1')
add('auto_transpose_steps','Transpose','S9_20',{4:.5},automation='4|0,0.5,1;2,0.4166666667,1;4,0.2916666667,1;6,0,1;8,0.5,1;10,0.7916666667,1;12,0.5,1')
# EQ combinations and actual amp/cab control cases.
eq={34:1,83:1,108:1,**{i:.5 for i in range(109,118)},118:0,119:1}
for sign in (1,-1):add(f'eq_pair_{sign}','EQ','S1',{**eq,112:.75,113:.5+sign*.25})
add('eq_hplp','EQ','S1',{**eq,118:.5,119:.5})
for model,start in [(0,85),(1,97)]:
 for g in (.5,.75):add(f'eq_model_{model}_{g}','EQ','S1',{34:model/2,83:1,start-1:1,**{i:.5 for i in range(start,start+9)},start+4:g,start+9:0,start+10:1})
for amp,gain,out in ((0,36,40),(1,41,48),(2,49,56)):
 base={32:1,33:0,34:amp/2,**{i:.5 for i in range(gain,out+1)}}
 for g in (0,.25,.5,.75,1):add(f'amp_{amp}_gain_{g}','Amp','S3',{**base,gain:g})
 for g in (0,.5,1):add(f'amp_{amp}_imd_{g}','Amp','S5',{**base,gain:g})
 cab={33:0,34:amp/2,57:1,58:amp/2,59:1,60+amp:0,63:.3,64:0,65:.5,66:.5,67:0,71:0}
 add(f'cab_{amp}_dynamic57','Cab','S1',cab)
 add(f'amp_cab_{amp}_central','Amp/Cab','S3',{**base,**cab})
# Host sync control and fixed 400ms (other physical offsets require actual parameter mapping).
dly={120:1,121:1,122:1,123:.5,124:.5,125:.295781821,127:0,128:0,130:.5,131:0}
for bpm in (80,120,160):add(f'delay_host_8D_{bpm}','Delay','S8',{**dly,126:.6},bpm=bpm)
# Sample-rate controls, preserve source waveforms at their actual rates.
for rate in (44100,96000):
 source=S/f'S2_18_{rate}.wav'
 subprocess.run(['ffmpeg','-v','error','-y','-i',str(S/'S2_-18.wav'),'-ar',str(rate),'-c:a','pcm_s32le',str(source)],check=True)
 for st in (0,-12,-5,7):add(f'rate_{rate}_tr_{st:+03d}','Transpose',source,{4:(st+12)/24},rate=rate)
with (R/'extra-plan.tsv').open('w',newline='') as f:w=csv.writer(f,delimiter='\t');w.writerow(['case','block','input','params','repeat','rate','bpm','automation']);w.writerows(rows)
print(len(rows),'extra cases')
