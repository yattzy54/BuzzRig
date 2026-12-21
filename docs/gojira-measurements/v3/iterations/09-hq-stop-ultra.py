#!/usr/bin/env python3
"""Reproduce the Ultra tail candidates without changing the working tree.
Run from repository root: python3 .../09-hq-stop-ultra.py NEW_OUT_DIR [--only-final]
Requires local DI used in 09-hq-stop-di, clang++ and macOS Accelerate.
Commercial tail levels are from 09-hq-stop-di-modes.txt (0.1 dB precision).
"""
import csv
import hashlib
import json
import math
import random
import re
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
REV = '4cb7db5'
SR = 48000
MODES = ('base', 'ahead15') if '--only-final' in sys.argv else ('base', 'level', 'rise', 'ahead5', 'ahead10', 'ahead15')
OUT = Path(sys.argv[1]).resolve()
OUT.mkdir(parents=True, exist_ok=False)


def git_file(path):
    return subprocess.check_output(['git', 'show', f'{REV}:{path}'])


def compile_variant(name):
    root = OUT / name
    paths = subprocess.check_output(['git', 'ls-tree', '-r', '--name-only', REV, 'src/dsp']).decode().splitlines()
    for path in paths + ['tests/pitch_cli.cpp', 'tests/dsp_benchmark.cpp']:
        dst = root / path
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(git_file(path))
    cpp = root / 'src/dsp/PolyPitchEngine.cpp'
    h = root / 'src/dsp/PolyPitchEngine.h'
    s = cpp.read_text()
    if name in ('level', 'rise'):
        guard = 'currentMode_ != QualityMode::Ultra || tl.eFast > 0.01f * tl.peak'
        if name == 'rise':
            header = h.read_text().replace('eFast = 0.0f, peak', 'eFast = 0.0f, eSlow = 0.0f, peak')
            header = header.replace('eWet = eFast = peak', 'eWet = eFast = eSlow = peak')
            header = header.replace('tailAlphaFast_ = 0.0f, tailAtk_', 'tailAlphaFast_ = 0.0f, tailAlphaSlow_ = 0.0f, tailAtk_')
            h.write_text(header)
            s = s.replace('tailAlphaFast_ = 1.0f - std::exp(-1.0f / (0.003f * sr));',
                          'tailAlphaFast_ = 1.0f - std::exp(-1.0f / (0.003f * sr));\n        tailAlphaSlow_ = 1.0f - std::exp(-1.0f / (0.006f * sr));')
            s = s.replace('if (tl.eFast > kAttackRatio * tl.eDry + kFloor)',
                          'tl.eSlow += tailAlphaSlow_ * (inNow[ch] * inNow[ch] - tl.eSlow);\n                if (tl.eFast > kAttackRatio * tl.eDry + kFloor)')
            guard += ' || tl.eFast > 1.5f * tl.eSlow'
        s = s.replace('if (tl.eFast > kAttackRatio * tl.eDry + kFloor)',
                      f'if (({guard}) && tl.eFast > kAttackRatio * tl.eDry + kFloor)')
    elif name.startswith('ahead'):
        seconds = int(name[5:]) / 1000
        s = s.replace('const int dryLen = std::max(1, latencySamples_);',
                      f'const int dryLen = std::max(1, latencySamples_);\n    const int attackAhead = std::min(dryLen, static_cast<int>({seconds} * sampleRate_));')
        s = s.replace('inNow[ch] = inVal;', '''if (currentMode_ == QualityMode::Ultra && attackAhead < dryLen) {
                int attackPos = dryPos_ + attackAhead;
                if (attackPos >= dryLen) attackPos -= dryLen;
                inNow[ch] = dryDelay_[static_cast<size_t>(ch)][static_cast<size_t>(attackPos)];
            } else {
                inNow[ch] = inVal;
            }''')
    cpp.write_text(s)
    exe = root / 'pitch_cli'
    subprocess.run(['clang++', '-std=c++20', '-O2', '-I' + str(root / 'src'), str(root / 'tests/pitch_cli.cpp'), str(cpp), '-framework', 'Accelerate', '-o', str(exe)], check=True)
    return exe


def read_float_wav(path):
    data = path.read_bytes()
    pos = 12
    while pos < len(data):
        chunk, size = struct.unpack_from('<4sI', data, pos)
        pos += 8
        if chunk == b'data':
            return struct.unpack_from(f'<{size // 4}f', data, pos)
        pos += size + (size & 1)
    raise ValueError(f'No data in {path}')


def write_float_wav(path, samples):
    data = struct.pack(f'<{len(samples)}f', *samples)
    path.write_bytes(b'RIFF' + struct.pack('<I', len(data) + 36) + b'WAVEfmt ' +
                     struct.pack('<IHHIIHH', 16, 3, 1, SR, SR * 4, 4, 32) +
                     b'data' + struct.pack('<I', len(data)) + data)


def db(samples):
    return 10 * math.log10(sum(v * v for v in samples) / len(samples) + 1e-20)


def render(name, input_path, label, st=7):
    dst = OUT / f'{label}-{name}-{st:+d}.wav'
    subprocess.run([str(bins[name]), str(input_path), str(dst), str(st), 'ultra'], check=True, capture_output=True)
    return read_float_wav(dst)


def window(samples, begin, end):
    return db(samples[int(begin * SR):int(end * SR)])


# Reconstruct precisely the input of the already measured commercial reference,
# without opening a second instance or touching the source audio files.
source = HERE / '09-hq-stop-di.py'
script = source.read_text().split('base = params()')[0]
old_argv = sys.argv
sys.argv = [str(source), str(OUT)]
exec(compile(script, str(source), 'exec'), {'__file__': str(source), '__name__': '__main__'})
sys.argv = old_argv
expected = '60fe79e9a585d841d5ae7e7b4d30ad421c64271096b84912178bbf3e435ab9fe'
assert hashlib.sha256((OUT / 'in_events.wav').read_bytes()).hexdigest() == expected
bins = {name: compile_variant(name) for name in MODES}
events = json.loads((OUT / 'events.json').read_text())
report = (HERE / '09-hq-stop-di-modes.txt').read_text().split('per-event 15-60 ms')[1]
refs = [[float(v) for v in re.findall(r'ref\s*(-?\d+\.\d+)', line)] for line in report.splitlines() if line.startswith(('A ', 'B '))]
assert len(events) == len(refs) == 31
# Independently replay the baseline envelope detector in aligned coordinates.
# The raw input alone supplies both dry and lookahead signals.
source_audio = read_float_wav(OUT / 'mono_events.wav')
for e in events:
    pos = e['pos']
    dry = fast = peak = 0.0
    hold = decay_count = hold_count = 0
    for i in range(pos - 28800, pos + 2880):
        dry += (1 - math.exp(-1 / 240)) * (source_audio[i] ** 2 - dry)
        fast += (1 - math.exp(-1 / 144)) * (source_audio[i + 1023] ** 2 - fast)
        peak = max(dry, peak * math.exp(-1 / 4800))
        if fast > 4 * dry + 1e-9:
            hold = 576
        if i >= pos + 720:
            decay_count += dry < .031622777 * peak
            hold_count += hold > 0
        hold = max(0, hold - 1)
    print(f'detector {e["di"]} {e["t_src"]:.2f} decay={decay_count/2160:.1%} hold={hold_count/2160:.1%}')
for name in MODES:
    for index, st in enumerate((-12, -5, 7)):
        x = render(name, OUT / 'mono_events.wav', 'events', st)
        delta = [db(x[e['pos'] + 720:e['pos'] + 2880]) - r[index] for e, r in zip(events, refs)]
        p90 = sorted(delta)[int(len(delta) * .9)]
        print(f'{name} {st:+d} p90 {p90:+.2f} share {sum(v > 6 for v in delta) / len(delta):.3%} max {max(delta):+.2f}', flush=True)
        for e, d in zip(events, delta):
            print(f'  {e["tier"]} {e["di"]} {e["t_src"]:.2f} {d:+.2f}')

# Full DI regression. The first candidate was checked on all eight original DIs;
# A01 rejects rise/ahead5/ahead10; ahead15 is checked on all eight DIs.
rows = list(csv.DictReader(open('docs/archive/v2/runs/2026-12-19-v2/di-items.tsv'), delimiter='\t'))
for row in rows:
    nm = row['name'].split()[0]
    for st in (-12, -5, 7):
        x = render('base', Path(row['path']), nm, st)
        for name in (name for name in MODES[1:] if nm == 'A01' or name in ('level', 'ahead15')):
            y = render(name, Path(row['path']), nm, st)
            delta = sorted(db(y[i:i + 4800]) - db(x[i:i + 4800]) for i in range(0, len(x) - 4800, 4800) if db(x[i:i + 4800]) > -80)
            print(f'DI {name} {nm} {st:+d} total {db(y)-db(x):+.5f} p1 {delta[len(delta)//100]:+.3f} min {delta[0]:+.3f}', flush=True)

# Low held notes and quiet re-attacks after a louder note. Fixed input levels,
# deterministic phase and noise; each re-attack stays on until the end.
for f in (41.2, 55, 82.4, 110, 196):
    x = [.03 * sum(math.sin(2 * math.pi * f * k * i / SR + .3 * k) / k for k in range(1, 12)) / 3 for i in range(3 * SR)]
    path = OUT / f'held-{f}.wav'
    write_float_wav(path, x)
    baseline = render('base', path, path.stem)
    for name in MODES[1:]:
        y = render(name, path, path.stem)
        print(f'held {name} {f} identical={baseline == y}', flush=True)
for gap in (.02, .04, .08):
    for level in (-12, -24, -36):
        for f in (41.2, 82.4):
            onset = 1 + gap
            rng = random.Random(3)
            x = []
            for i in range(2 * SR):
                t = i / SR
                loud = .04 * sum(math.sin(2 * math.pi * 55 * k * t + .3 * k) / k for k in range(1, 12)) / 3 * max(0, min(1, (1.003 - t) / .003))
                quiet = .04 * 10 ** (level / 20) * sum(math.sin(2 * math.pi * f * k * (t - onset) + .7 * k) / k for k in range(1, 12)) / 3 * max(0, min(1, (t - onset) / .003))
                x.append(loud + quiet + 1e-5 * (rng.random() - .5))
            path = OUT / f'quiet-{gap}-{level}-{f}.wav'
            write_float_wav(path, x)
            baseline = render('base', path, path.stem)
            for name in MODES[1:]:
                y = render(name, path, path.stem)
                first = window(y, onset, onset + .02) - window(baseline, onset, onset + .02)
                second = window(y, onset + .02, onset + .06) - window(baseline, onset + .02, onset + .06)
                print(f'quiet {name} gap={gap} level={level} f={f} delta {first:+.2f} {second:+.2f}', flush=True)
