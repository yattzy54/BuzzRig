#!/usr/bin/env python3
"""13-glide: repeat timing after automation (<=1 sample vs static), continuous tone and tail.
Usage: python 13-glide.py WORKDIR RENDER. Requires numpy and ffmpeg.
Render metrics: peak, maximum adjacent-sample difference and its time, and
minimum 20 ms RMS in the sustained sweep, relative to the preceding wet tone.
The latter metrics are descriptive: tape speed changes frequency, including
zero/reverse speed for extreme automation, and the HPF attenuates low notes.
"""
import hashlib
from pathlib import Path
import subprocess
import sys
import time
import wave
import numpy as np

work = Path(sys.argv[1]).resolve()
work.mkdir(parents=True, exist_ok=True)
exe = Path(sys.argv[2]).resolve()
failures = 0
print('binary', hashlib.sha256(exe.read_bytes()).hexdigest(), flush=True)


def write(path, x, sr):
    with wave.open(str(path), 'wb') as f:
        f.setparams((2, 2, sr, 0, 'NONE', ''))
        f.writeframes(np.repeat(np.round(x * 32767).astype('<i2'), 2).tobytes())


def read(path):
    return np.frombuffer(subprocess.check_output(['ffmpeg', '-v', 'error', '-i', str(path), '-f', 'f32le', '-']), '<f4').reshape(-1, 2)


def render(name, source, block, initial, curve=None, feedback=0, mix=100, pp=0):
    target = work / (name + '.wav')
    args = [str(exe), '--all-off', '--in', str(source), '--out', str(target), '--block', str(block), '--alloc-check', '--print-latency', '--sr-check']
    for key, value in dict(postFxSecOn=1, dlyOn=1, dlyMix=mix, dlyTime=initial, dlyFb=feedback, dlyPingPong=pp, dlyDrive=0, dlyTone=5, dlySync='Free').items():
        args += ['--set', f'{key}={value}']
    if curve:
        args += ['--automate-env', 'dlyTime=' + curve]
    start = time.perf_counter()
    run = subprocess.run(args, capture_output=True, text=True, check=True)
    elapsed = time.perf_counter() - start
    y = read(target)
    assert np.isfinite(y).all()
    assert 'alloc_check_probe_active\t1' in run.stdout
    assert 'alloc_check_new_calls\t0' in run.stdout
    print(name, f'wall={elapsed:.3f}s', run.stdout.strip(), run.stderr.strip(), flush=True)
    return y


def metrics(name, y, sr):
    d = np.abs(np.diff(y, axis=0))
    i, c = np.unravel_index(d.argmax(), d.shape)
    print(name, 'peak', float(np.max(np.abs(y))), 'max step', float(d[i,c]), 'time', (i+1)/sr, flush=True)


for sr in (44100, 48000, 96000):
    x = np.zeros(sr * 7)
    x[4 * sr] = .25
    src = work / f'impulse-{sr}.wav'
    write(src, x, sr)
    for dest in (20, 1500):
        origin = 1500 if dest == 20 else 20
        ref = render(f'static-{sr}-{dest}', src, 512, dest)
        assert np.max(np.abs(ref[:,0])) >= .01, 'missing static echo'
        peak = int(np.argmax(np.abs(ref[:,0])))
        for block in (64, 512):
            moved = render(f'settle-{sr}-{dest}-{block}', src, block, origin, f'0:{origin},1:{origin},2:{dest}')
            assert np.max(np.abs(moved[:,0])) >= .01, 'missing automated echo'
            delta = int(np.argmax(np.abs(moved[:,0]))) - peak
            passed = abs(delta) <= 1
            failures += not passed
            print('SETTLE', sr, dest, block, delta, 'PASS' if passed else 'FAIL', flush=True)

sr = 48000
t = np.arange(sr * 8) / sr
curve = '0:300,1:300,3:500,4:500,6:300,8:300'
for freq in (55, 440):
    x = .125 * np.sin(2*np.pi*freq*t)
    # Smooth release at 4 s; automation continues on feedback tail.
    x *= np.clip((4-t)/.02, 0, 1)
    src = work / f'note-{freq}.wav'
    write(src, x, sr)
    for b in (64, 512):
        y = render(f'note-{freq}-{b}', src, b, 300, curve, feedback=75)
        metrics(f'note-{freq}-{b}', y, sr)
        # RMS of 20 ms windows during the sweep, relative to steady wet tone.
        steady = np.sqrt(np.mean(y[int(.6*sr):int(.9*sr),0]**2))
        rms = np.sqrt(np.mean(y[sr:3*sr,0].reshape(-1,sr//50)**2,axis=1))
        print('RMS_MIN_DB', freq, b, 20*np.log10(max(rms.min(),1e-12)/steady), flush=True)
        # Zero-crossing rate on first sweep (feedback can add multiple pitches).
        for a,z in ((.6,.9),(2,2.5)):
            segment = y[int(a*sr):int(z*sr),0]
            crossings = np.flatnonzero((segment[:-1] < 0) & (segment[1:] >= 0))
            print('CROSSING_RATE_HZ', freq, b, a, z, sr/np.median(np.diff(crossings)) if len(crossings)>1 else 'N/A', flush=True)
for b in (64,512):
    source = Path('docs/archive/v2/ab-verification/work/in/DI_A01.wav')
    y = render(f'di-{b}', source, b, 300, curve, feedback=75, mix=50, pp=1)
    metrics(f'di-{b}', y, sr)

for b in (64, 512):
    y = render(f'extreme-{b}', work/'note-440.wav', b, 20,
               '0:20:1,1:1500:1,2:20:1,3:1500:1,4:20:1,5:1500:1,6:20', feedback=100, pp=1)
    metrics(f'extreme-{b}', y, sr)

print("settling failures", failures, flush=True)
sys.exit(bool(failures))
