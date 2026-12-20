#!/usr/bin/env python3
"""Run from the repo root: python3 .../00b-od-drt.py BASE CANDIDATE NEW_RUN_DIR."""
import array
import math
from pathlib import Path
import struct
import subprocess
import sys
import xml.etree.ElementTree as ET

FIXTURES = Path(__file__).resolve().parent
ARCHIVE = Path('docs/archive/v2')
PARAMS = FIXTURES / '00b-od-drt-direct.json'
LEGACY = FIXTURES / '00b-od-drt-v4.xml'
DI = ARCHIVE / 'ab-verification/work/in/DI_A01.wav'
S1 = ARCHIVE / 'inputs/synthetic/S1.wav'
S2 = ARCHIVE / 'inputs/synthetic/S2_-36.wav'


def render(exe, work, name, source, block, options):
    cmd = [str(exe), '--in', str(source), '--out', str(work / (name + '.wav')),
           '--block', str(block), '--warmup-sec', '0', '--print-state',
           '--print-latency', '--alloc-check', '--sr-check', '--state-check', *options]
    with (work / (name + '.log')).open('w') as log:
        subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, check=True)
    lines = (work / (name + '.log')).read_text().splitlines()
    if any('state_check: FAIL' in line for line in lines):
        raise AssertionError('state-check failed: ' + name)
    values = dict(line.split('\t', 1) for line in lines if line.count('\t') == 1)
    for key, expected in {'latency_samples': '58', 'state_check_params': '130',
                          'state_check_param_mismatch': '0', 'state_check_slot_mismatch': '0',
                          'state_check_latency_after_prepare': '58', 'alloc_check_probe_active': '1',
                          'alloc_check_new_calls': '0'}.items():
        if values.get(key) != expected:
            raise AssertionError((name, key, values.get(key), expected))
    ids = [line.split('\t')[0] for line in (FIXTURES / '00a-params.tsv').read_text().splitlines()[1:]]
    return {key: float(values[key]) for key in ids}


def samples(path):
    with path.open('rb') as f:
        if f.read(12)[8:] != b'WAVE':
            raise ValueError(path)
        while header := f.read(8):
            tag, size = struct.unpack('<4sI', header)
            if tag == b'data':
                values = array.array('f', f.read(size))
                if sys.byteorder != 'little':
                    values.byteswap()
                return values
            f.seek(size + size % 2, 1)
    raise ValueError(path)


def difference(a, b):
    if len(a) != len(b):
        raise AssertionError('different lengths')
    peaks = [0.0, 0.0]
    for i, (x, y) in enumerate(zip(a, b)):
        if not (math.isfinite(x) and math.isfinite(y)):
            raise AssertionError('nonfinite sample')
        peaks[i % 2] = max(peaks[i % 2], abs(x - y))
    return peaks


def xml_state(path):
    root = ET.parse(path).getroot()
    if root.attrib['t3kStateVersion'] != '7':
        raise AssertionError('wrong state version')
    params = {e.attrib['id']: e.get('value') for e in root.findall('PARAM')}
    if len(params) != 130 or len(root.findall('PARAM')) != 130:
        raise AssertionError('wrong number of parameter IDs')
    return params, [
        ET.tostring(e) for e in root if e.tag != 'PARAM']


def main():
    baseline, candidate, work = map(Path, sys.argv[1:])
    baseline, candidate, work = baseline.resolve(), candidate.resolve(), work.resolve()
    work.mkdir(parents=True, exist_ok=False)
    for name, source, block, automation in [
        ('S1-512', S1, 512, []), ('S1-64', S1, 64, []),
        ('DI-512', DI, 512, []), ('DI-64', DI, 64, []), ('S2-64', S2, 64, []),
        ('DI-auto', DI, 64, ['--automate', 'odDrive=0:10', '--automate', 'drtDist=10:0']),
    ]:
        saved = work / (name + '-v7.xml')
        resaved = work / (name + '-resaved.xml')
        direct = render(baseline, work, name + '-direct', source, block, ['--params', str(PARAMS), *automation])
        loaded = render(candidate, work, name + '-loaded', source, block, ['--fixture-in', str(LEGACY), '--fixture-out', str(saved), *automation])
        reopened = render(candidate, work, name + '-reopened', source, block, ['--fixture-in', str(saved), '--fixture-out', str(resaved), *automation])
        if direct != loaded or loaded != reopened:
            raise AssertionError((name, {k: (direct[k], loaded[k], reopened[k]) for k in direct if direct[k] != loaded[k] or loaded[k] != reopened[k]}))
        if xml_state(saved) != xml_state(resaved):
            raise AssertionError('XML roundtrip differs: ' + name)
        a, b, c = [samples(work / (name + '-' + branch + '.wav')) for branch in ('direct', 'loaded', 'reopened')]
        ab, bc = difference(a, b), difference(b, c)
        print(name, 'direct/loaded', ab, 'loaded/reopened', bc, flush=True)
        if max(ab + bc) > 1e-5:
            raise AssertionError('audio difference exceeds -100 dBFS')
        if name == 'DI-512':
            for pedal in ('odOn', 'drtOn'):
                render(baseline, work, pedal + '-off', source, block, ['--params', str(PARAMS), '--set', pedal + '=0'])
                delta = difference(a, samples(work / (pedal + '-off.wav')))
                print(pedal + '-off', delta, flush=True)
                if min(delta) <= 1e-5:
                    raise AssertionError('pedal is ineffective')


if __name__ == '__main__':
    main()
