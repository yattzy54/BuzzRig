#!/usr/bin/env python3
"""Independent 09-hq-stop-ultra inputs and commercial comparison.
From repo root: python3 .../09-hq-stop-ultra-heldout.py NEW_OUT_DIR BASE_CLI CAND_CLI
Prepare both RPPs, render the two DSPs and (with --capture) run isolated REAPER
instances. Without --capture, render each generated RPP separately and rerun
with --evaluate to read the reference WAVs and existing engine renders.
"""
import csv
import hashlib
import json
import math
import random
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
OUT = Path(sys.argv[1]).resolve()
BASE, CAND = [Path(p).resolve() for p in sys.argv[2:4]]
SR = 48000
source = HERE / '09-hq-stop-di.py'
old = sys.argv
sys.argv = [str(source), str(OUT)]
ns = {'__file__': str(source)}
exec(compile(source.read_text().split('rows = list')[0], str(source), 'exec'), ns)
sys.argv = old


def power_db(x):
    return 10 * math.log10(sum(v*v for v in x) / len(x) + 1e-20)


def read_left(path):
    data = path.read_bytes()
    i = 12
    while i < len(data):
        chunk, length = struct.unpack_from('<4sI', data, i)
        i += 8
        if chunk == b'fmt ':
            fmt = struct.unpack_from('<HHIIHH', data, i)
            assert fmt[2] == SR
        if chunk == b'data':
            assert fmt[5] == 32
            return struct.unpack_from(f'<{length//4}f', data, i)[::fmt[1]]
        i += length + (length & 1)
    raise ValueError(f'No data in {path}')


def prepare(name, sequence, events):
    inp = OUT / f'{name}_stereo.wav'
    ns['wr'](inp, [sequence, sequence])
    json.dump(events, (OUT / f'{name}.json').open('w'), indent=2)
    ns['rpp'].__globals__['DUR'] = len(sequence) / SR
    base = ns['params']()
    state = {i: value[0] for i, value in base.items()}
    for i in ns['OFF']:
        state[i] = 0
    state[0] = state[1] = .5
    state.update({16: 1, 7: 1, 4: 19/24})
    project = OUT / f'{name}.rpp'
    project.write_text(ns['rpp'](inp, OUT / f'{name}_ref.wav', state, base))
    print(name, 'input_sha', hashlib.sha256(inp.read_bytes()).hexdigest(), 'N', len(events), flush=True)
    for tag, exe in [('base', BASE), ('candidate', CAND)]:
        subprocess.run([str(exe), str(inp), str(OUT / f'{name}_{tag}.wav'), '7', 'ultra'], check=True)
    if '--capture' in sys.argv:
        subprocess.run([ns['REAPER'], '-newinst', '-nosplash', '-renderproject', str(project)], check=True)


if '--evaluate' not in sys.argv:
    # The 15 ms tap was frozen before these nine combinations were rendered.
    seq = [0.0] * 72000
    events = []
    for residual in (-60, -66, -72):
        for onset in (.035, .05, .065):
            rng = random.Random(137)
            events.append({'name': f'stop_{residual}_{onset}', 'pos': len(seq) + SR})
            for i in range(2 * SR):
                t = i / SR
                chord = .04 * sum(math.sin(2*math.pi*f*k*t+.3*k)/k for f in (41.2, 61.8, 82.4) for k in range(1, 12)) / 9
                chord *= max(0, min(1, (1.003-t)/.003))
                noise = 10 ** (residual/20) * (1 + 3*max(0, min(1, (t-1-onset)/.005)))
                seq.append(chord + noise * (rng.random() - .5) * math.sqrt(12))
            seq += [0.0] * 24000
    prepare('independent', seq + [0.0] * 24000, events)

    # Select by input alone, with the original tier A/B criteria. The first
    # two recordings contain no eligible stops. Merge closer than 300 ms.
    rows = list(csv.DictReader(open('docs/archive/v2/runs/2026-12-19-v2/di-items.tsv'), delimiter='\t'))
    root = Path(rows[0]['path']).parent
    names = ('67-GTR MAIN 1-260612_1902.wav', '54-Guitar Second L-260505_1931.wav', '71-GTR  ADD 1-260612_1850.wav')
    seq = [0.0] * 72000
    events = []
    for j, filename in enumerate(names):
        file = root / filename
        x = ns['load'](str(file))
        a, b = set(ns['events'](x, 10, 15)), set(ns['events'](x, 5, 10))
        accepted = []
        for t in sorted(a | b):
            if t < 28800 or (accepted and t - accepted[-1] < .3 * SR):
                continue
            accepted.append(t)
            seg = x[t-28800:t+24000]
            for i in range(240):
                seg[i] *= i / 240
            events.append({'name': f'H{j+1} {t/SR:.2f} {"A" if t in a else "B"}', 'pos': len(seq) + 28800})
            seq += seg + [0.0] * SR
        print(f'H{j+1} SHA {ns["sha"](file)} events {len(accepted)}')
    prepare('heldout', seq + [0.0] * 24000, events)

for name in ('independent', 'heldout'):
    ref = OUT / f'{name}_ref.wav'
    if not ref.exists():
        print('Reference pending:', ref)
        continue
    audio = [read_left(OUT / f'{name}_{tag}.wav') for tag in ('ref', 'base', 'candidate')]
    delta = [[], []]
    for event in json.load((OUT / f'{name}.json').open()):
        start, end = event['pos'] + 720, event['pos'] + 2880
        levels = [power_db(x[start:end]) for x in audio]
        d = [levels[1]-levels[0], levels[2]-levels[0]]
        print(name, event['name'], 'ref/base/candidate', *(f'{v:.2f}' for v in levels), 'delta', *(f'{v:+.2f}' for v in d))
        for i in range(2):
            delta[i].append(d[i])
    for tag, values in zip(('base', 'candidate'), delta):
        print(name, tag, 'p90', sorted(values)[int(.9*len(values))], 'share', sum(v > 6 for v in values)/len(values))
