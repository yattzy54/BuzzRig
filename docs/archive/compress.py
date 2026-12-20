"""Losslessly archive completed WAV render files and verify decoded PCM hashes."""
from pathlib import Path
import concurrent.futures, csv, subprocess
D=Path(__file__).parent

def pcm_hash(path):
    return subprocess.check_output(['ffmpeg','-v','error','-i',str(path),'-map','0:a:0','-c:a','pcm_s24le','-f','hash','-hash','sha256','-']).strip()
def compress(src):
    dest=src.with_suffix('.flac')
    subprocess.run(['ffmpeg','-v','error','-y','-i',str(src),'-c:a','flac','-compression_level','5',str(dest)],check=True)
    if pcm_hash(src)!=pcm_hash(dest): raise RuntimeError(f'PCM mismatch: {src}')
    src.unlink(); return dest.name
if __name__=='__main__':
    complete=set()
    for path in D.glob('runs*.tsv'):
        complete.update(row['case'] for row in csv.DictReader(path.open(),delimiter='\t') if row['status']=='ok')
    paths=[p for p in (D/'raw').glob('*.wav') if p.stem in complete]
    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
        for name in pool.map(compress,paths): print(name,flush=True)
