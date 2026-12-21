#!/usr/bin/env python3
"""Archived fixes/stage9-rt.md zipper-energy method, dlyTime only.
Usage: python 13-glide-zipper.py WORKDIR RENDER. 48 kHz, 1.5 s of 440 Hz.
The threshold of -70 dB comes from fixes/param-smoothing.md. The block-1
render is the reference for each range and executable; report both 64/512.
"""
from pathlib import Path
import subprocess
import sys
import wave
import numpy as np

work = Path(sys.argv[1]).resolve(); work.mkdir(parents=True, exist_ok=True)
exe = Path(sys.argv[2]).resolve()
sr = 48000
source = work / 'sine.wav'
x = .125 * np.sin(2*np.pi*440*np.arange(int(1.5*sr))/sr)
with wave.open(str(source), 'wb') as f:
    f.setparams((2,2,sr,0,'NONE',''))
    f.writeframes(np.repeat(np.round(x*32767).astype('<i2'),2).tobytes())


def spectrum(lo, hi, block):
    path = work / f'{lo}-{hi}-{block}.wav'
    subprocess.run([str(exe), '--in',str(source),'--out',str(path),'--quiet','--all-off',
                    '--set','postFxSecOn=1','--set','dlyOn=1','--block',str(block),
                    '--warmup-sec','0.02' if block==1 else '1.0',
                    '--automate',f'dlyTime={lo}:{hi}'],check=True,capture_output=True)
    y=np.frombuffer(subprocess.check_output(['ffmpeg','-v','error','-i',str(path),'-f','f32le','-']),'<f4').reshape(-1,2)
    signal=y[int(.2*sr):,0].astype(np.float64)
    return np.abs(np.fft.rfft(signal*np.hanning(len(signal))))**2, np.fft.rfftfreq(len(signal),1/sr)


fails=0
for lo,hi in ((20,1500),(300,500),(380,400)):
    ref,f=spectrum(lo,hi,1)
    for block in (64,512):
        candidate,_=spectrum(lo,hi,block)
        mask=np.zeros_like(f,dtype=bool)
        for h in range(1,7):
            for k in range(1,5):
                for sign in (-1,1):
                    fc=h*440+sign*k*sr/block
                    if 25<fc<sr/2-25 and min(abs(fc-j*440) for j in range(60))>10:
                        mask |= np.abs(f-fc)<=3
        excess=max(candidate[mask].sum()-ref[mask].sum(),0)
        db=10*np.log10(excess/(ref.sum()+1e-30)+1e-12)
        passed=db<=-70
        fails+=not passed
        print(lo,hi,block,round(float(db),2),'PASS' if passed else 'FAIL',flush=True)
sys.exit(bool(fails))
