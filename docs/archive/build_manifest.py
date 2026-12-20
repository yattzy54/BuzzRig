from pathlib import Path
import csv,hashlib,subprocess,json,concurrent.futures
D=Path(__file__).parent
rows=[]
for p in sorted(D.glob('runs*.tsv')):
    for r in csv.DictReader(p.open(),delimiter='\t'):
        if r['status']=='ok': rows.append((p.name,r))
def inspect(pair):
    log,r=pair; p=D/'raw'/f"{r['case']}.flac"
    info=json.loads(subprocess.check_output(['ffprobe','-v','error','-select_streams','a:0','-show_entries','stream=sample_rate,channels,bits_per_raw_sample,duration','-of','json',str(p)]))['streams'][0]
    return [r['case'],f'raw/{p.name}',r['probe'],'Stereo' if log=='runs-stereo.tsv' else 'Mono',info['sample_rate'],info['channels'],info['bits_per_raw_sample'],info['duration'],r['pdc'],p.stat().st_size,hashlib.sha256(p.read_bytes()).hexdigest(),log]
with (D/'manifest.csv').open('w',newline='') as f,concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
    w=csv.writer(f);w.writerow(['case','audio','input','input_mode','rate_hz','channels','bits','duration_sec','pdc_before_render','bytes','sha256','settings_log']);w.writerows(pool.map(inspect,rows))
with (D/'case-settings.csv').open('w',newline='') as f:
    w=csv.writer(f);w.writerow(['case','param_index','param_name','formatted_value'])
    params={x['index']:x['name'] for x in csv.DictReader((D/'parameters.tsv').open(),delimiter='\t')}
    for _,r in rows:
        for v in r['settings'].split(';'):
            if '=' in v:
                i,value=v.split('=',1);w.writerow([r['case'],i,params[i],value])
