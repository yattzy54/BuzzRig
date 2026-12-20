#!/usr/bin/env python3
"""00c-pdc: eight dry Live/HQ x WOW x OCT combinations.

Run from the repo root: python3 .../00c-pdc.py RENDERER NEW_RUN_DIR
Exit code 1 if any |measured - reported| > 1 sample (criterion fixed before the run).
"""
import itertools
import math
from pathlib import Path
import runpy
import subprocess
import sys

HERE = Path(__file__).resolve().parent
helpers = runpy.run_path(str(HERE / '00b-od-drt.py'))
samples, S1 = helpers['samples'], helpers['S1']
IMPULSE = 48000
TOL = 1


def run(exe, work, name, block, hq, wow, octv):
    out = work / (name + '.wav')
    sets = dict(pitchHq=hq, pitchSecOn=1, wowOn=wow, wowMix=0, octOn=octv,
                octDry=100, oct1=0, oct2=0)
    cmd = [str(exe), '--in', str(S1), '--out', str(out), '--all-off', '--block', str(block),
           '--print-latency', '--alloc-check', '--sr-check', '--quiet']
    for key, value in sets.items():
        cmd += ['--set', f'{key}={value}']
    done = subprocess.run(cmd, capture_output=True, text=True, check=True)
    (work / (name + '.log')).write_text(done.stdout + done.stderr)
    text = done.stdout + done.stderr
    values = dict(line.split('\t', 1) for line in text.splitlines() if line.count('\t') == 1)
    reported = int(values['latency_samples'])
    if values.get('alloc_check_new_calls') != '0':
        raise AssertionError((name, 'operator new in callback'))
    data = samples(out)
    if len(data) // 2 != 144001:
        raise AssertionError((name, 'length'))
    peaks = []
    for ch in (0, 1):
        channel = data[ch::2]
        k = max(range(len(channel)), key=lambda i: abs(channel[i]))
        peaks.append((k - IMPULSE, channel[k]))
    return reported, peaks


def main():
    exe, work = (Path(a).resolve() for a in sys.argv[1:3])
    work.mkdir(parents=True, exist_ok=False)
    failures = 0
    print('block hq wow oct reported measuredL measuredR errorL errorR peakL peakR verdict')
    for block, hq, wow, octv in itertools.product((64, 512, 1024), (0, 1), (0, 1), (0, 1)):
        name = f'b{block}-hq{hq}-wow{wow}-oct{octv}'
        reported, peaks = run(exe, work, name, block, hq, wow, octv)
        errs = [p[0] - reported for p in peaks]
        ok = all(abs(e) <= TOL for e in errs)
        failures += not ok
        print(block, hq, wow, octv, reported, peaks[0][0], peaks[1][0], errs[0], errs[1],
              round(peaks[0][1], 5), round(peaks[1][1], 5), 'PASS' if ok else 'FAIL', flush=True)
    print('rows failed:', failures)
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
