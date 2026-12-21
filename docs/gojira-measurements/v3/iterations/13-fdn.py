#!/usr/bin/env python3
"""M6 offline comparison. WAV outputs stay in the supplied run directory."""
import array
import math
import re
import xml.etree.ElementTree as ET
from pathlib import Path
import subprocess
import sys
import time
import wave
import struct

base, candidate, directory = map(Path, sys.argv[1:4])
directory.mkdir(parents=True, exist_ok=True)
archive = Path('docs/archive')
source = archive / 'v2/inputs/synthetic/S8.wav'
reference = archive / 'v2/runs/2026-12-19-v2/raw/reference/reverb_0_0.5.wav'


def decode(path, band=None):
    args = ['ffmpeg', '-v', 'error', '-i', str(path)]
    if band:
        args += ['-af', f'bandpass=f={band}:width_type=o:width=1']
    raw = subprocess.check_output(args + ['-f', 'f32le', '-ar', '48000', '-ac', '2', '-'])
    return array.array('f', raw)


def render(exe, src, name, mode=None, duck=0, mix=100, block=512, extra=()):
    path = directory / (name + '.wav')
    params = dict(postFxSecOn=1, revOn=1, revMix=mix, revDecay=5,
                  revShimmer=0, revDark=0, revLowCut=40, revHighCut=16000)
    if mode is not None:
        params.update(revMode=mode, revDuck=duck)
    args = [str(exe), '--all-off', '--in', str(src), '--out', str(path), '--block', str(block), '--alloc-check', '--sr-check']
    for key, value in params.items():
        args += ['--set', f'{key}={value}']
    start = time.perf_counter()
    run = subprocess.run(args + list(extra), text=True, capture_output=True, check=True)
    assert 'alloc_check_new_calls\t0' in run.stdout + run.stderr
    info = re.search(r"Rendered .* latency (\d+)", run.stdout + run.stderr)
    assert info, run.stdout + run.stderr
    print(name, f'wall={time.perf_counter()-start:.3f}s', info.group(), flush=True)
    return path


def db(value):
    return 20 * math.log10(max(value, 1e-12))


def rms(values):
    return math.sqrt(sum(x*x for x in values)/len(values))


def t20(values, start):
    # Schroeder integration; regression over -5 to -25 dB in 10 ms increments.
    energies = []
    for i in range(start, min(len(values), start + 48000*20*2), 960):
        energies.append(sum(x*x for x in values[i:i+960]))
    total = sum(energies)
    remaining = total
    points = []
    for i, e in enumerate(energies):
        level = 10*math.log10(max(remaining / max(total, 1e-30), 1e-30))
        if -25 <= level <= -5:
            points.append((i*.01, level))
        remaining -= e
    if len(points) < 3:
        return float('nan')
    mx = sum(x for x, _ in points)/len(points)
    my = sum(y for _, y in points)/len(points)
    slope = sum((x-mx)*(y-my) for x,y in points)/sum((x-mx)**2 for x,_ in points)
    return -60/slope


def metrics(path, latency):
    x = decode(path)
    start = (48000+latency)*2
    x = x[start:start+48000*20*2]
    peak = max(map(abs,x))
    onset = next(i//2/48 for i,v in enumerate(x) if abs(v)>peak*.001)
    left, right = x[::2], x[1::2]
    corr = sum(a*b for a,b in zip(left,right))/math.sqrt(sum(a*a for a in left)*sum(b*b for b in right))
    late = x[9600:19200]
    density = sum(abs(v)>rms(late) for v in late)/len(late)
    bands = [t20(decode(path, band), start) for band in (125,500,2000,8000)]
    print(path.stem, f'onset_ms={onset:.3f} peak_db={db(peak):.3f} corr={corr:.3f} density={density:.3f} RT60={bands}', flush=True)
    return onset,bands[1]


baseline = directory/'base-imp.wav'
if not baseline.exists():
    render(base,source,'base-imp')
metrics(baseline,58)
metrics(reference,0)
legacy = render(candidate,source,'legacy','Legacy')
assert decode(baseline) == decode(legacy), 'Legacy changed'
for mode, bounds, onset_bounds in [('Room',(0.7,1.8),(3,15)),('Hall',(3,6),(15,35)),('Plate',(1.8,3.5),(2,10))]:
    path = render(candidate,source,mode,mode)
    onset, rt = metrics(path,58)
    assert bounds[0] <= rt <= bounds[1] and onset_bounds[0] <= onset <= onset_bounds[1], mode
    for block in (64,1024):
        test = render(candidate, source, f'{mode}-{block}',mode,block=block)
        assert max(abs(a-b) for a,b in zip(decode(path),decode(test))) <= 1e-6
    for rate in (44100,96000):
        sr_source = directory/f'input-{rate}.wav'
        if not sr_source.exists():
            subprocess.run(['ffmpeg','-v','error','-i',str(source),'-ar',str(rate),'-c:a','pcm_f32le',str(sr_source)],check=True)
        test = render(candidate,sr_source,f'{mode}-{rate}',mode)
        _, other = metrics(test, 58)
        assert abs(other/rt-1) <= .15

probe = directory/'probe.wav'
with wave.open(str(probe),'wb') as out:
    out.setparams((2,2,48000,0,'NONE','not compressed'))
    for i in range(48000*4):
        t=i/48000
        value=.25*math.sin(2*math.pi*220*t) if .05<t<.35 else .4*math.sin(2*math.pi*55*t) if .6<t<1.6 else 0
        pcm=int(value*32767)
        out.writeframesraw(struct.pack('<hh',pcm,pcm))
for mode in ('Legacy','Room','Hall','Plate'):
    clean=decode(render(candidate,probe,f'{mode}-probe',mode))
    for depth in (50,100):
        wet=decode(render(candidate,probe,f'{mode}-duck-{depth}',mode,depth))
        window=slice(96000,144000)
        gr=db(rms(wet[window])/rms(clean[window]))
        print(mode,depth,'GR',gr,flush=True)
        assert abs(gr+.18*depth) <= .1
    dry=decode(render(candidate,probe,f'{mode}-dry',mode,mix=0))
    assert dry == decode(render(candidate,probe,f'{mode}-dry-duck',mode,100,mix=0))
    for name in ('A02','B02'):
        di=archive/f'v2/ab-verification/work/in/DI_{name}.wav'
        result=decode(render(candidate,di,f'{mode}-{name}',mode,100))
        assert all(map(math.isfinite,result))
        print(mode,name,'RMS',db(rms(result)),'peak',db(max(map(abs,result))),flush=True)
automation = render(candidate,probe,'automation','Room',100,extra=('--automate-env','revMode=0:1:1,0.65:2:1,1.3:3:1,2.1:0','--state-check'))

assert all(map(math.isfinite, decode(automation)))

# Legacy migration onto an instance with non-default parameters, plus non-default round trip.
old_fixture = directory/'legacy.xml'
old = render(base,probe,'old-fixture',extra=('--fixture-out',str(old_fixture)))
new_fixture = directory/'restored.xml'
restored = directory/'restored.wav'
run = subprocess.run([str(candidate),'--in',str(probe),'--out',str(restored),
                      '--set','revMode=Plate','--set','revDuck=100',
                      '--fixture-in',str(old_fixture),'--fixture-after-load',
                      '--fixture-out',str(new_fixture),'--state-check'],capture_output=True,text=True,check=True)
assert decode(old) == decode(restored)
params = {e.attrib['id']: float(e.attrib['value']) for e in ET.parse(new_fixture).getroot().findall('PARAM')}
assert params['revMode'] == 0 and params['revDuck'] == 0
print('legacy fixture restored after non-default: bit-exact',flush=True)
render(candidate,probe,'plate-state','Plate',100,extra=('--state-check',))
for name in ('A02','B02'):
    di=archive/f'v2/ab-verification/work/in/DI_{name}.wav'
    control=decode(render(base,di,f'base-{name}'))
    for mode in ('Legacy','Room','Hall','Plate'):
        clean=decode(render(candidate,di,f'{mode}-{name}-unducked',mode))
        if mode=='Legacy':
            assert clean==control
        print(mode,name,'unducked RMS',db(rms(clean)),'base',db(rms(control)),flush=True)
