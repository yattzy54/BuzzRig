#!/usr/bin/env python3
"""06-modern-fit2 · hostile inputs (full-scale noise, -90 dBFS noise, 30 Hz square, impulses, DC step, 1e-30 noise, +4 dBFS sine, silence) at 54 knob corners: finite, bounded, silent tail:
  uv run --offline --with numpy python3 docs/gojira-measurements/v3/iterations/06-modern-fit2-stress.py <fuzz_test> <work dir>   (from the repo root)"""
import importlib.util,subprocess,sys,itertools,numpy as np
from pathlib import Path
spec=importlib.util.spec_from_file_location('e00','docs/gojira-measurements/v3/iterations/00e-vintage.py'); e00=importlib.util.module_from_spec(spec); spec.loader.exec_module(e00); base=e00.base
BIN=sys.argv[1]; W=Path(sys.argv[2]); W.mkdir(parents=True,exist_ok=True)
rng=np.random.default_rng(5); sr=48000
parts=[('white noise 0 dBFS',(rng.uniform(-1,1,sr)).astype(np.float64)),('white noise -90 dBFS',rng.uniform(-1,1,sr)*10**(-90/20)),
       ('full-scale 30 Hz square',np.sign(np.sin(2*np.pi*30*np.arange(sr)/sr))),('impulses',np.where(np.arange(sr)%4800==0,1.0,0.0)),
       ('DC step +0.5',np.concatenate([np.zeros(sr//2),0.5*np.ones(sr//2)])),('denormal-level noise 1e-30',rng.uniform(-1,1,sr)*1e-30),
       ('+4 dBFS 60 Hz sine (over)',1.6*np.sin(2*np.pi*60*np.arange(sr)/sr)),('silence',np.zeros(sr))]
x=np.concatenate([p for _,p in parts]); src=W/'stress.wav'; base.write_wav_f32(src,x,x,sr)
worst=0; bad=0; n=0
for fz,bs,tr,lv in itertools.product((0,25,100),(-12,0,12),(-12,0,12),(-18,18)):
    for mode in (1,):
        out=W/'o.wav'; subprocess.run([BIN,'--render',str(src),str(out),f'fuzz={fz}',f'bass={bs}',f'treble={tr}',f'level={lv}',f'mode={mode}'],check=True)
        y=base.read_wav(out)[1]; n+=1
        if not np.isfinite(y).all(): bad+=1; print('NON-FINITE',fz,bs,tr,lv)
        worst=max(worst,np.max(abs(y)))
        # silence tail after the last segment must decay to ~0
        tail=y[-sr//4:]
        if np.max(abs(tail))>1e-4: print('tail not silent',fz,bs,tr,lv,np.max(abs(tail)))
print('renders',n,'non-finite',bad,'worst peak %.2f (%.1f dBFS)'%(worst,20*np.log10(worst)))
