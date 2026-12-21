#!/usr/bin/env python3
"""M6, compare zero-depth compatibility and wet gain on low notes and archived DI."""
import array
import hashlib
import math
from pathlib import Path
import struct
import subprocess
import sys
import time
import wave

base, candidate, directory = map(Path, sys.argv[1:4])
directory.mkdir(parents=True, exist_ok=True)
probe = directory / 'probe.wav'
with wave.open(str(probe), 'wb') as out:
    out.setparams((2, 2, 48000, 0, 'NONE', 'not compressed'))
    frames = bytearray()
    for i in range(48000 * 4):
        t = i / 48000
        x = .25 * math.sin(2 * math.pi * 220 * t) if .05 < t < .35 else .4 * math.sin(2 * math.pi * 55 * t) if .6 < t < 1.6 else 0
        frames.extend(struct.pack('<hh', int(x * 32767), int(x * 32767)))
    out.writeframes(frames)


def render(exe, source, name, depth=None, mix=100, block=512, extra=()):
    output = directory / f'{name}.wav'
    args = [str(exe), '--all-off', '--in', str(source), '--out', str(output), '--block', str(block), '--alloc-check', '--sr-check']
    for key, value in dict(postFxSecOn=1, dlyOn=1, dlyMix=mix, dlyTime=400, dlyFb=80, dlyPingPong=0, dlyDrive=0, dlyTone=5, dlySync='Free').items():
        args += ['--set', f'{key}={value}']
    if depth is not None:
        args += ['--set', f'dlyDuck={depth}']
    start = time.perf_counter()
    run = subprocess.run(args + list(extra), text=True, capture_output=True, check=True)
    elapsed = time.perf_counter() - start
    print(name, f'wall={elapsed:.3f}s', run.stdout.strip(), run.stderr.strip(), flush=True)
    raw = subprocess.check_output(['ffmpeg', '-v', 'error', '-i', str(output), '-f', 'f32le', '-'])
    values = array.array('f', raw)
    assert all(map(math.isfinite, values))
    return values


def rms(values):
    return math.sqrt(sum(x * x for x in values) / len(values))


def ratio(a, b):
    return 20 * math.log10(max(rms(a), 1e-12) / max(rms(b), 1e-12))


for binary in (base, candidate):
    print(binary, hashlib.sha256(binary.read_bytes()).hexdigest())
for src in (probe, Path('docs/archive/v2/ab-verification/work/in/DI_A02.wav'), Path('docs/archive/v2/ab-verification/work/in/DI_B02.wav')):
    print(src, hashlib.sha256(src.read_bytes()).hexdigest())
    prefix = src.stem
    control = render(base, src, prefix + '-base')
    zero = render(candidate, src, prefix + '-zero', 0)
    assert control == zero, 'Duck 0 changed the original render'
    active = render(candidate, src, prefix + '-100', 100)
    print(prefix, 'zero bit-exact, GR RMS', round(ratio(active, zero), 3), 'dB')
    if src == probe:
        half = render(candidate, src, prefix + '-50', 50)
        for start, end in ((.8, 1.0), (1.3, 1.5), (1.7, 1.9), (2.1, 2.3), (2.8, 3.0)):
            window = slice(round(start * 96000), round(end * 96000))
            half_gr = ratio(half[window], zero[window])
            full_gr = ratio(active[window], zero[window])
            print('window', start, end, '50/100', round(half_gr, 3), round(full_gr, 3))
            if start in (0.8, 1.3):
                assert abs(half_gr + 9) <= 0.1 and abs(full_gr + 18) <= 0.1
        for block in (64, 1024):
            result = render(candidate, src, prefix + f'-block{block}', 100, block=block)
            delta = max(abs(a - b) for a, b in zip(active, result))
            print('block', block, 'peak difference', delta)
            assert delta <= 1e-6
        for exe, depth, name in ((base, None, 'dry-base'), (candidate, 100, 'dry-active')):
            result = render(exe, src, name, depth, mix=0)
            if depth is None:
                dry = result
            else:
                assert result == dry, 'Dry signal changed'
        render(candidate, src, 'automate', 100, extra=('--automate-env', 'dlyDuck=0:0:1,0.65:100:1,1.3:0:1,1.5:100:1,2.1:0', '--state-check'))
        bypass = render(candidate, src, 'bypass', 100, extra=('--automate-env', 'postFxSecOn=0:1:1,1.1:0:1,2.1:1'))
        assert max(abs(x) for x in bypass[round(2.12 * 96000):]) < 1e-5
