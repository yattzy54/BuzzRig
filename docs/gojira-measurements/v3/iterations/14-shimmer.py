#!/usr/bin/env python3
"""M6 test of the independent Shimmer, WAVs only in the run directory."""
import array
import math
from pathlib import Path
import subprocess
import sys
import time
import wave

base, candidate, run = [Path(p).resolve() for p in sys.argv[1:4]]
run.mkdir(parents=True, exist_ok=True)
archive = Path('docs/archive/v2')
source = archive / 'inputs/synthetic/S8.wav'
reference = archive / 'runs/2026-12-19-v2/raw/reference/reverb_1_0.5.wav'
legacy = dict(revOn=1, revMix=100, revDecay=5, revShimmer=100,
              revDark=0, revLowCut=40, revHighCut=6500)
shimmer = dict(shimmerOn=1, shimmerMix=100, shimmerDuck=0,
               shimmerDamping=6500, shimmerPitch=4, shimmerDecay=4.5)


def render(exe, src, tag, params, block=512, extra=()):
    out = run / f'{tag}.wav'
    command = [str(exe), '--all-off', '--in', str(src), '--out', str(out),
               '--block', str(block), '--alloc-check', '--sr-check', '--set', 'postFxSecOn=1']
    for key, value in params.items():
        command.extend(['--set', f'{key}={value}'])
    start = time.monotonic()
    result = subprocess.run(command + list(extra), capture_output=True, text=True, check=True)
    log = result.stdout + result.stderr
    assert 'alloc_check_new_calls\t0' in log, log
    assert 'latency ' in log, log
    print(tag, f'wall={time.monotonic()-start:.3f}', log.strip().replace('\n', ' '), flush=True)
    return out


def decode(path, band=0):
    command = ['ffmpeg', '-v', 'error', '-i', str(path)]
    if band:
        command += ['-af', f'bandpass=f={band}:width_type=o:width=1']
    return array.array('f', subprocess.check_output(command + ['-ar', '48000', '-ac', '2', '-f', 'f32le', '-']))


def rms(x):
    return math.sqrt(sum(v*v for v in x)/max(1, len(x)))


def db(v):
    return 20*math.log10(max(v, 1e-12))


def metrics(path, onset_sample):
    x = decode(path)[onset_sample*2:]
    assert all(map(math.isfinite, x))
    peak = max(map(abs, x))
    onset = next((i//2/48 for i,v in enumerate(x) if abs(v)>peak*.001), -1)
    left, right = x[::2], x[1::2]
    corr = sum(a*b for a,b in zip(left,right))/max(1e-30, math.sqrt(sum(a*a for a in left)*sum(b*b for b in right)))
    rt = []
    for band in (125,500,2000,8000):
        v = decode(path, band)[onset_sample*2:]
        e = [sum(t*t for t in v[i:i+960]) for i in range(0,len(v),960)]
        total = remaining = sum(e)
        pts = []
        for i, sample in enumerate(e):
            level = 10*math.log10(max(remaining/max(total,1e-30),1e-30))
            if -25 <= level <= -5:
                pts.append((i*.01,level))
            remaining -= sample
        if len(pts)<3:
            rt.append(float('nan'))
            continue
        mx = sum(a for a,b in pts)/len(pts)
        my = sum(b for a,b in pts)/len(pts)
        slope = sum((a-mx)*(b-my) for a,b in pts)/sum((a-mx)**2 for a,b in pts)
        rt.append(round(-60/slope,3))
    print(path.stem, f'onset_ms={onset:.3f} peak_db={db(peak):.2f} corr={corr:.3f} RT60={rt}', flush=True)
    return rt


def probe(sr, freq, anti=False):
    path = run / f'probe-{sr}-{freq}-{anti}.wav'
    samples = array.array('h')
    for i in range(sr*10):
        v = int(12000*math.sin(2*math.pi*freq*i/sr)) if i<sr else 0
        samples.extend((v,-v if anti else v))
    with wave.open(str(path),'wb') as f:
        f.setparams((2,2,sr,0,'NONE',''))
        f.writeframes(samples.tobytes())
    return path


def spectrum(x, f):
    # Direct complex projection of a Hann-windowed segment.
    w = 2*math.pi*f/48000
    a=b=0.0
    for i,v in enumerate(x):
        v *= .5-.5*math.cos(2*math.pi*i/len(x))
        a += v*math.cos(w*i)
        b += v*math.sin(w*i)
    return math.hypot(a,b)/len(x)


old = render(base,source,'base-legacy',legacy)
new = render(candidate,source,'candidate-legacy',legacy)
assert decode(old)==decode(new), 'Legacy changed'
print('Legacy bitwise PASS', flush=True)
for path,start in [(old,48058),(reference,48000),(render(candidate,source,'separate',shimmer),48058)]:
    result = metrics(path,start)
    if path.stem == 'separate':
        assert abs(result[1]/4.5-1) <= 0.20, "default decay calibration"
short = probe(48000,220)
dry = decode(render(candidate,short,'dry',{}))
assert dry==decode(render(candidate,short,'mix0',dict(shimmer,shimmerMix=0)))
assert dry==decode(render(base,short,'base-dry',{}))
for index, semitones in enumerate((-12,0,5,7,12,24)):
    x = decode(render(candidate,short,f'pitch-{index}',dict(shimmer,shimmerPitch=index,shimmerDecay=15)))
    assert all(map(math.isfinite,x))
    assert max(map(abs,x[:480])) < 1e-7
    assert rms(x[-96000:]) < rms(x[96000:192000])
    expected = 220*2**(semitones/12)
    frequencies=[expected*2**(c/1200) for c in range(-100,101,10)]
    for channel in (0,1):
        section=x[48000+channel:96000:2]
        levels=[spectrum(section,f) for f in frequencies]
        cents=1200*math.log2(frequencies[levels.index(max(levels))]/expected)
        print('pitch',semitones,'channel',channel,'peak_cents',round(cents,1),'line_db',round(db(max(levels)),2),
              'tail_1_2_db',db(rms(x[96000:192000])),'tail_last_db',db(rms(x[-96000:])),flush=True)
        assert abs(cents)<=50, "pitch accuracy"
    print("PASS pitch accuracy", flush=True)
# Long-tail pitch tap must recover at least 6 dB over the compensated-only pilot.
x = decode(run/'pitch-4.wav')
section = x[144000:192000:2]
shifted = db(max(spectrum(section,440*2**(c/1200)) for c in range(-50,51,10)))
print('late +12 line dBFS',shifted,flush=True)
assert shifted >= -54.28
for sr in (44100,48000,96000):
    x=decode(render(candidate,probe(sr,55,True),f'low-anti-{sr}',dict(shimmer,shimmerPitch=5,shimmerDecay=15,stereoIn=1),64))
    assert all(map(math.isfinite,x)) and rms(x[96000:192000])>1e-6
    assert rms(x[-96000:]) < rms(x[96000:192000])
    print('low anti-phase',sr,'tail',db(rms(x[96000:192000])),db(rms(x[-96000:])),flush=True)
for block in (64,1024):
    x=decode(render(candidate,short,f'block-{block}',shimmer,block))
    y=decode(render(candidate,short,f'block-control-{block}',shimmer,512))
    print('block delta',block,max(abs(a-b) for a,b in zip(x,y)),flush=True)
    assert max(abs(a-b) for a,b in zip(x,y)) <= 1e-6

for di in ('DI_A01.wav', 'DI_B01.wav'):
    src = archive / 'ab-verification/work/in' / di
    for tag, exe, params in [('legacy',base,dict(legacy,revMix=35)),('shimmer',candidate,dict(shimmer,shimmerMix=35))]:
        x=decode(render(exe,src,f'{di}-{tag}',params,64,extra=('--tail-sec','5')))
        assert all(map(math.isfinite,x))
        print(di,tag,'peak',db(max(map(abs,x))),'rms',db(rms(x)),flush=True)
auto=decode(render(candidate,short,'automation',dict(shimmer,shimmerDecay=15),64,extra=(
    '--automate-env','shimmerPitch=0:0,0.2:5,0.4:2,0.6:4,0.8:1,1:5',
    '--automate-env','shimmerDamping=0:200,0.8:14000,1:200',
    '--automate-env','shimmerDecay=0:0.2,0.6:15,1:0.2',
    '--automate-env','shimmerOn=0:1,2:0:1,4:1:1')))
assert all(map(math.isfinite,auto))
step, at = max((abs(auto[i]-auto[i-2]),i) for i in range(2,len(auto)))
print('automation peak',db(max(map(abs,auto))),'step',step,'time',at//2/48000,
      'tail after re-enable',db(rms(auto[48000*8:])),flush=True)
assert step <= 0.025
assert max(map(abs,auto[48000*8:]))<1e-5

# Wet-only Duck: compare the sustained tone, then the same tail after release.
wet = decode(render(candidate,short,'duck-control',shimmer))
ducked = decode(render(candidate,short,'duck-max',dict(shimmer,shimmerDuck=100)))
active = db(rms(ducked[48000:86400]))-db(rms(wet[48000:86400]))
tail = db(rms(ducked[288000:384000]))-db(rms(wet[288000:384000]))
print('duck active/tail delta dB',active,tail,flush=True)
assert active < -15 and abs(tail) < 0.1
# Exact source identification by archive plan and cases.json; equal 48.313667 s.
ref = archive / 'runs/2026-12-19-v2/raw/reference/shimmer_mid_A01.wav'
for tag,exe,params in [('legacy',base,dict(legacy,revMix=35,revDecay=6,revHighCut=16000)),
                       ('shimmer',candidate,dict(shimmer,shimmerMix=35,shimmerDecay=9.1,shimmerDamping=14000))]:
    p=render(exe,archive/'ab-verification/work/in/DI_A01.wav',f'A01-ref-{tag}',params,512,extra=('--tail-sec','1','--compensate-latency'))
    x=decode(p)
    y=decode(ref)
    n=min(len(x),len(y))
    print('A01 compared',tag,'frames',n//2,'rms',db(rms(x[:n])), 'ref_rms',db(rms(y[:n])),flush=True)

# M6 decay and correlation for every interval, plus the endpoint settings.
for index in (0,1,2,3,5):
    p = render(candidate,source,f'impulse-pitch-{index}',dict(shimmer,shimmerPitch=index))
    metrics(p,48058)
for decay in (0.2,0.5,1,2,15):
    p = render(candidate,source,f'impulse-decay-{decay}',dict(shimmer,shimmerDecay=decay))
    result = metrics(p,48058)
    assert abs(result[1]/decay-1) <= 0.20, "endpoint decay calibration"

# The new mode is serial and opt-in: the other FDN modes retain their samples.
for mode in ('Room','Hall','Plate'):
    params = dict(legacy,revMode=mode,revShimmer=0)
    a = decode(render(base,short,f'{mode}-base',params))
    b = decode(render(candidate,short,f'{mode}-candidate',params))
    c = decode(render(candidate,short,f'{mode}-shimmer-mix0',dict(params,shimmerOn=1,shimmerMix=0)))
    assert a==b==c
    print(mode,'legacy and independent Mix 0 bitwise PASS',flush=True)

# Descriptive high-frequency stress: 10 kHz shifted by two octaves folds to 8 kHz at 48 kHz.
for index in (1,5):
    p = render(candidate,probe(48000,10000),f'high-alias-{index}',
               dict(shimmer,shimmerPitch=index,shimmerDecay=15,shimmerDamping=14000))
    x = decode(p)
    section = x[48000:96000:2]
    levels = [max(spectrum(section,f+c) for c in range(-60,61,10)) for f in (8000,10000)]
    print('pitch index',index,'fold 8k / input 10k line dBFS',*[round(db(v),2) for v in levels],flush=True)
