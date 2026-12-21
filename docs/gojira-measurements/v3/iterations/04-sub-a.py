#!/usr/bin/env python3
"""Run from root: python 04-sub-a.py pre|post|amp|extra RUN_DIR. Requires numpy/scipy."""
from pathlib import Path
import hashlib
import subprocess
import random
import sys
import numpy as np
from scipy.io import wavfile
from scipy import signal

mode, work = sys.argv[1], Path(sys.argv[2])
archive = Path('docs/archive')
inputs = {
    's2': archive / 'v2/inputs/synthetic/S2_-18.wav',
    'low': archive / 'thall-chug-tc05/inputs/tc05_chug_in.wav',
    'di': archive / 'v2/ab-verification/work/in/DI_A01.wav',
}

def read(path):
    rate, x = wavfile.read(path)
    if np.issubdtype(x.dtype, np.integer):
        x = x.astype(np.float64) / (2 ** (8 * x.dtype.itemsize - 1))
    return rate, np.asarray(x, dtype=np.float32).reshape(len(x), -1)

def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def db(x):
    return 20 * np.log10(max(float(x), 1e-12))

def rms(x):
    return np.sqrt(np.mean(np.square(x.astype(np.float64))))

def line(x, rate, hz):
    t = np.arange(len(x))/rate
    return abs(2*np.mean(x*np.exp(-2j*np.pi*hz*t)))

def peak_hz(x, rate):
    spec = abs(np.fft.rfft(x*np.hanning(len(x))))
    k = np.argmax(spec[1:]) + 1
    a, b, c = np.log(np.maximum(spec[k-1:k+2], 1e-20))
    return (k + 0.5*(a-c)/(a-2*b+c))*rate/len(x)

def run(tag, rate, x, cutoff, block=512):
    raw = work / f'{tag}.raw'
    if mode == 'pre':
        x.tofile(raw)
    path = work / f'{tag}-{mode}-{cutoff}-{block}.raw'
    cmd = [str(work / ('base' if mode == 'pre' else 'candidate')), str(rate), str(block), str(x.shape[1]), str(cutoff), str(raw), str(path)]
    p = subprocess.run(cmd, check=True, capture_output=True, text=True)
    print(tag, cutoff, block, p.stdout.strip(), flush=True)
    return np.fromfile(path, dtype=np.float32).reshape(x.shape)

def baseline(tag, x):
    return np.fromfile(work / f'{tag}-pre-125-512.raw', dtype=np.float32).reshape(x.shape)

if mode == 'extra':
    rate = 48000
    t = np.arange(2*rate)/rate
    # Mono, hard attack and hard stop. Gap is long enough to expose stale reads.
    x = (0.25*np.sin(2*np.pi*55*t)*((t>=0.1)&(t<0.7))).astype(np.float32).reshape(-1,1)
    for tag, data in [('mono-stop', x), ('mono-tone', (0.12*np.sin(2*np.pi*200*t)).astype(np.float32).reshape(-1,1))]:
        mode = 'pre'; b = run(tag,rate,data,125,64)
        mode = 'post'; y = run(tag,rate,data,125,64)
        assert np.isfinite(y).all()
        if tag == 'mono-tone':
            cents = 1200*np.log2(peak_hz(y[rate//2:rate*3//2,0],rate)/100)
            print('mono cents',cents); assert abs(cents) < 1
        else:
            for name, result in [('base',b),('candidate',y)]:
                print(name, 'last 0.5s peak dBFS', db(np.max(np.abs(result[-rate//2:]))),
                      'first > -60dBFS ms', 1000*np.flatnonzero(np.abs(result[:,0])>0.001)[0]/rate - 100)
    sys.exit(0)

if mode == 'amp':
    rng = random.Random(4206)
    print('amp renderer sha', sha(work / 'amp-render'))
    for tag in ('low', 'di'):
        rate, x = read(inputs[tag])
        delay = round(rate * 0.0012)
        dry = np.zeros_like(x); dry[delay:] = x[:-delay]
        wavfile.write(work/f'{tag}-sum-raw.wav', rate, dry + 0.5*baseline(tag, x))
        for cutoff in ('raw', 100, 125, 150):
            target = work/f'{tag}-amp-{cutoff}.wav'
            if not target.exists():
                cmd = [str(work/'amp-render'), '--all-off', '--in', str(work/f'{tag}-sum-{cutoff}.wav'),
                       '--out', str(target), '--block', '512', '--set', 'ampSecOn=1', '--set', 'ampChannel=2',
                       '--set', 'ampUseNam=0', '--set', 'cabSecOn=1', '--cab-preset', 'A=2',
                       '--set', 'cabAOn=1', '--set', 'cabBOn=0', '--sr-check', '--alloc-check', '--print-latency']
                subprocess.run(cmd, check=True)
            _, before = read(work/f'{tag}-sum-{cutoff}.wav')
            _, after = read(target)
            print(f'{tag} {cutoff} pre_rms={db(rms(before)):.3f} pre_peak={db(np.max(np.abs(before))):.3f} '
                  f'amp_rms={db(rms(after)):.3f} amp_peak={db(np.max(np.abs(after))):.3f}')
        for stage in ('sum', 'amp'):
            # Equal RMS over common active 100 ms frames, derived from dry DI.
            hop = rate//10
            frames = len(x)//hop
            active = np.sqrt(np.mean(x[:frames*hop].reshape(frames,hop,-1)**2,axis=(1,2))) > 10**(-45/20)
            assert np.any(active)
            audio = [read(work/f'{tag}-{stage}-{fc}.wav')[1] for fc in (100,125,150)]
            levels = [rms(y[:frames*hop].reshape(frames,hop,-1)[active]) for y in audio]
            target = min(levels)
            order = [0,1,2,1]  # repeat 125 Hz as hidden control
            rng.shuffle(order)
            dest = work/'blind'/f'{tag}-{stage}'
            dest.mkdir(parents=True, exist_ok=True)
            key = []
            for i, index in enumerate(order):
                wavfile.write(dest/f'{i+1}.wav', rate, (audio[index]*(target/levels[index])).astype(np.float32))
                key.append(f'{i+1}: {(100,125,150)[index]} Hz')
            (work/f'{tag}-{stage}-key.txt').write_text('\n'.join(key)+'\n')
    sys.exit(0)

print('binary', sha(work / ('base' if mode == 'pre' else 'candidate')))
for rate in (44100, 48000, 96000):
    t = np.arange(4*rate)/rate
    for hz in (125, 200, 250, 500, 51.913, 55, 61.735):
        s = (0.12*np.sin(2*np.pi*hz*t)).astype(np.float32)
        x = np.column_stack((s, s))
        tag = f'tone-{rate}-{hz}'
        y = run(tag, rate, x, 125)
        steady = y[rate:3*rate, 0]
        f = peak_hz(steady, rate)
        cents = 1200*np.log2(f/(hz/2))
        print(f'  hz={f:.5f} cents={cents:.4f} line_dBFS={db(line(steady,rate,hz/2)):.4f}')
        assert np.array_equal(y[:,0], y[:,1])
        if mode == 'post':
            b = baseline(tag, x)
            change = db(line(steady,rate,hz/2)/line(b[rate:3*rate,0],rate,hz/2))
            expected = -10*np.log10(1+(np.tan(np.pi*hz/2/rate)/np.tan(np.pi*125/rate))**4)
            print(f'  filter change={change:.4f} theory={expected:.4f}')
            assert abs(change-expected) < 0.1
            if hz == 200:
                assert abs(cents) < 1
                for block in (64, 1024, 511):
                    other = run(tag, rate, x, 125, block)
                    assert np.array_equal(y, other)

# Stress exact cancellation in Splice's linked mid detector separately.
rate = 48000
t = np.arange(4*rate)/rate
s = (0.12*np.sin(2*np.pi*200*t)).astype(np.float32)
x = np.column_stack((s,-s))
y = run('antiphase', rate, x, 125)
assert np.array_equal(y[:,0], -y[:,1])
print('antiphase dominant Hz', peak_hz(y[rate:3*rate,0],rate))

for tag, source in inputs.items():
    rate, x = read(source)
    print(tag, 'input_sha', sha(source), 'rate', rate, 'frames', len(x))
    for cutoff in ((125,) if mode == 'pre' or tag == 's2' else (100,125,150)):
        y = run(tag, rate, x, cutoff)
        print(f'  voice RMS={db(rms(y)):.3f} peak={db(np.max(np.abs(y))):.3f}')
        if mode == 'post':
            b = baseline(tag, x)
            sos = signal.butter(2, cutoff, fs=rate, output='sos')
            delta = np.max(np.abs(y-signal.sosfilt(sos,b,axis=0)))
            print(f'  independent scipy filter max_diff={delta:.3g}')
            assert delta < 1e-5
            if tag != 's2':
                # Offline hypothesis audition copies. Align by nominal Splice delay;
                # the future real-time graph and bypass are covered in 04-sub-b.
                delay = round(rate*0.0012)
                dry = np.zeros_like(x); dry[delay:] = x[:-delay]
                summed = dry + 0.5*y
                print(f'  sum RMS={db(rms(summed)):.3f} peak={db(np.max(np.abs(summed))):.3f}')
                wavfile.write(work/f'{tag}-sum-{cutoff}.wav',rate,summed)
        if tag == 's2':
            refpath = archive/'v2/runs/2026-12-19-v2/raw/reference/oct_13_1.wav'
            _, ref = read(refpath)
            print('Gojira OCT1 input same, reference_sha', sha(refpath))
            for i,hz in enumerate((41.2,55,61.74,73.42,82.41,110,147,220,440,880,1760,3520)):
                sl = slice(int(rate*(1.5+2*i)),int(rate*(2.5+2*i)))
                print(f'  {hz:g}Hz -> {peak_hz(y[sl,0],rate):.3f}Hz ref {peak_hz(ref[sl,0],rate):.3f}Hz; rms {db(rms(y[sl,0])):.2f} ref {db(rms(ref[sl,0])):.2f} dBFS')
