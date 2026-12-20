"""Validate file headers and hashes, summarize case coverage and candidate files."""
from pathlib import Path
import csv,hashlib,subprocess,json,collections,math,sys
D=Path(__file__).parent;R=D/'runs/2026-12-19-v2';M=R/'metrics';M.mkdir(exist_ok=True)
def sha(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def read(p,delimiter=','):
 return list(csv.DictReader(p.open(),delimiter=delimiter)) if p.exists() else []
def re_zero(id):return id.startswith('pedal_') and id.endswith('_level_0') or id.startswith('stereo_') and id.endswith(('_L','_R')) or id in ('stereo_delay_anti','stereo_delay_anti_r02')
plans={};logs={}
for fname in ('plan.tsv','extra-plan.tsv','stereo-plan.tsv','repeat-plan.tsv'):
 for r in read(R/fname,'\t'):plans[r['case']]=r
for fname in ('pilot.tsv','static.tsv','extra.tsv','stereo.tsv','repeat.tsv'):
 for r in read(R/fname,'\t'):logs[r['case']]=r
existing={r['case']:r for r in read(R/'manifest.csv')};input_hash={}
previous=read(R/'verified-manifest.csv') if '--append' in sys.argv else []
prior_reference={r['case']:r for r in previous if r['variant']=='reference'}
prior_candidate={r['output']:r for r in previous if r['variant']!='reference'}
with (R/'plan.csv').open('w',newline='') as f,(R/'verified-manifest.csv').open('w',newline='') as mf:
 w=csv.writer(f);w.writerow(['case','block','input','group','rate','mode','repeat','requested_parameters','automation','status','reason'])
 mw=csv.writer(mf);mw.writerow(['case','variant','source','source_sha256','output','sha256','sample_rate','channels','codec','frames','peak_dbfs','clipped_samples','silence','status'])
 for id in dict.fromkeys([*logs,*plans]):
  p=plans.get(id,{});l=logs.get(id,{});source=p.get('input',l.get('input',''));path=R/'raw/reference'/f'{id}.wav';status='ok' if l.get('status')=='ok' and path.exists() else 'pending_or_failed';reason=l.get('settings','') if l.get('status')=='ERROR' else ''
  if status=='ok' and id in prior_reference:
   cached=prior_reference[id];status=cached['status']
   if id=='stereo_delay_anti':status='ok';reason='Reproduced digital cancellation in Ping Pong mode';cached['status']=status
   mw.writerow(cached.values());input_hash[source]=cached['source_sha256']
  elif status=='ok':
   info=json.loads(subprocess.check_output(['ffprobe','-v','error','-show_streams','-of','json',str(path)]))['streams'][0];sr=int(info['sample_rate']);expected=int(p.get('rate') or 48000);frames=round(float(info['duration'])*sr);e=existing.get(id,{})
   if sr!=expected or int(info['channels'])!=2:status='invalid_format';reason=f'expected {expected} Hz stereo'
   if not e:
    import array,math
    raw=subprocess.check_output(['ffmpeg','-v','error','-i',str(path),'-f','f32le','-']);x=array.array('f');x.frombytes(raw);peak=max(map(abs,x));clip=sum(abs(v)>=.999999 for v in x);e={'peak_dbfs':20*math.log10(max(peak,1e-12)),'clipped_samples':clip}
   clip=int(e.get('clipped_samples',0));silent=float(e.get('peak_dbfs',-240))<=-239
   if clip:status='clipping';reason='PCM24 clipped samples'
   if silent and id not in ('oct_13_0','mono_route_anti') and not re_zero(id):status='inspect_silence';reason='zero signal'
   if source not in input_hash:input_hash[source]=sha(Path(source))
   mw.writerow([id,'reference',source,input_hash[source],str(path.relative_to(R)),sha(path),sr,info['channels'],info['codec_name'],frames,e['peak_dbfs'],clip,silent,status])
  group='A' if '_A0' in id or id.startswith(tuple(f'di_{i}_' for i in range(1,7))) else 'B' if id.startswith(('di_7_','di_8_')) else 'synthetic'
  w.writerow([id,p.get('block','pilot'),source,group,p.get('rate','48000'),'Stereo' if id.startswith('stereo_') else 'Mono',p.get('repeat',1),p.get('params',''),p.get('automation',''),status,reason])
# Verify candidate WAVs as well; the float32 files retain peaks above full scale.
with (R/'verified-manifest.csv').open('a',newline='') as mf:
 mw=csv.writer(mf)
 import array
 for path in sorted((R/'raw/candidate').glob('*.wav')):
  case=next((id for id in sorted(plans,key=len,reverse=True) if path.stem.startswith(id+'_')),None)
  if case is None:continue
  if str(path.relative_to(R)) in prior_candidate:mw.writerow(prior_candidate[str(path.relative_to(R))].values());continue
  source=plans[case]['input'];info=json.loads(subprocess.check_output(['ffprobe','-v','error','-show_streams','-of','json',str(path)]))['streams'][0];sr=int(info['sample_rate']);frames=round(float(info['duration'])*sr)
  data=array.array('f');data.frombytes(subprocess.check_output(['ffmpeg','-v','error','-i',str(path),'-f','f32le','-']));peak=max(map(abs,data));clip=sum(abs(v)>=1 for v in data);bad=sum(not math.isfinite(v) for v in data);silent=peak<=1e-12
  mw.writerow([case,path.stem[len(case)+1:],source,input_hash.get(source) or sha(Path(source)),str(path.relative_to(R)),sha(path),sr,info['channels'],info['codec_name'],frames,20*math.log10(max(peak,1e-12)),clip,silent,'invalid' if bad or sr!=48000 else 'float_over_fullscale' if clip else 'ok'])
