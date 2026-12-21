#!/usr/bin/env python3
"""06-modern-fit2 · all archived DI files (DI_A01..B02) through the new and the previous core at five knob corners: finite, peak, RMS:
  uv run --offline --with numpy python3 docs/gojira-measurements/v3/iterations/06-modern-fit2-di.py <new bin> <old bin> <work dir>   (from the repo root)"""
import importlib.util,subprocess,sys,numpy as np
from pathlib import Path
spec=importlib.util.spec_from_file_location('e00','docs/gojira-measurements/v3/iterations/00e-vintage.py'); e00=importlib.util.module_from_spec(spec); spec.loader.exec_module(e00); base=e00.base
NEW,OLD,W=sys.argv[1],sys.argv[2],Path(sys.argv[3]); W.mkdir(parents=True,exist_ok=True)
def db(x): return 20*np.log10(max(x,1e-12))
SET=[('center',['fuzz=50','bass=0','treble=0']),('fuzz100 bass-12',['fuzz=100','bass=-12','treble=0']),('fuzz100 bass+12 tre+12',['fuzz=100','bass=12','treble=12']),('fuzz0 tre-12',['fuzz=0','bass=0','treble=-12']),('fuzz25 bass-12 tre-12',['fuzz=25','bass=-12','treble=-12'])]
for f in sorted(Path('docs/archive/v2/ab-verification/work/in').glob('DI_*.wav')):
    sr,x,_,_=base.read_wav(f)
    n=min(len(x),int(8*sr)); src=W/f.name; base.write_wav_f32(src,x[:n],x[:n],sr)
    line=[]
    for name,args in SET:
        outs=[]
        for tag,b in (('new',NEW),('old',OLD)):
            o=W/f'{f.stem}_{tag}.wav'; subprocess.run([b,'--render',str(src),str(o),'mode=1']+args,check=True); outs.append(base.read_wav(o)[1])
        y,yo=outs; assert np.isfinite(y).all()
        line.append('%s: pk %.1f rms %.1f (old rms %.1f)'%(name,db(np.max(abs(y))),db(np.sqrt(np.mean(y**2))),db(np.sqrt(np.mean(yo**2)))))
    print(f.name,'sr',sr,'in rms %.1f'%db(np.sqrt(np.mean(x[:n]**2)))); print('   '+'\n   '.join(line))
