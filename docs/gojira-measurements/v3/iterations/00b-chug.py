#!/usr/bin/env python3
"""Run from repo root: python3 .../00b-chug.py BASE CANDIDATE NEW_RUN_DIR."""
import json
import math
from pathlib import Path
import runpy
import struct
import sys
import xml.etree.ElementTree as ET

FIXTURES = Path(__file__).resolve().parent
previous = runpy.run_path(str(FIXTURES / '00b-od-drt.py'))
render, samples, difference, xml_state = (previous[k] for k in
                                          ('render', 'samples', 'difference', 'xml_state'))
S1, S2, DI = (previous[k] for k in ('S1', 'S2', 'DI'))
REGISTRY, old_only = previous['REGISTRY'], previous['old_only']
law_marked_bytes = previous['law_marked_bytes']
ISOLATE = {'preFxSecOn': 0, 'odOn': 0, 'drtOn': 0}


def make_fixture(work, amount):
    # Derive from the archived v4 template, without current-version defaults.
    legacy = ET.parse(previous['LEGACY'])
    direct = json.loads(previous['PARAMS'].read_text())
    overrides = dict(ISOLATE, chug=amount)
    for param in legacy.getroot().findall('PARAM'):
        if param.attrib['id'] in overrides:
            param.set('value', str(overrides[param.attrib['id']]))
    direct.update(overrides)
    xml = work / f'chug-{amount}-v4.xml'
    control = work / f'chug-{amount}-direct.json'
    legacy.write(xml, encoding='utf-8')
    control.write_text(json.dumps(direct, indent=2))
    return xml, control


def wav_format(path):
    with path.open('rb') as f:
        if f.read(12)[8:] != b'WAVE':
            raise AssertionError(path)
        while header := f.read(8):
            tag, size = struct.unpack('<4sI', header)
            if tag == b'fmt ':
                return struct.unpack('<HHIIHH', f.read(16))
            f.seek(size + size % 2, 1)
    raise AssertionError(path)


def audio(work, name, branch):
    path = work / f'{name}-{branch}.wav'
    if wav_format(path) != (3, 2, 48000, 384000, 8, 32):
        raise AssertionError(f'Unexpected WAV format: {path}')
    return samples(path)


def db(value):
    return 20 * math.log10(max(value, 1e-12))


def main():
    baseline, candidate, work = (Path(arg).resolve() for arg in sys.argv[1:])
    work.mkdir(parents=True, exist_ok=False)
    fixtures = {amount: make_fixture(work, amount) for amount in (0, 50, 100)}
    cases = [(f'{name}-{amount}', source, block, amount, [])
             for name, source, block in [('S1-512', S1, 512), ('DI-512', DI, 512),
                                         ('S2quiet-64', S2, 64),
                                         ('S2loud-1024', S2.with_name('S2_-6.wav'), 1024)]
             for amount in fixtures]
    cases.append(('DI-auto-64', DI, 64, 50, ['--automate-env', 'chug=0:50,2:100,4:0,6:50:1']))
    states = {}
    for name, source, block, amount, automation in cases:
        _, control = fixtures[amount]
        states[name] = render(baseline, work, name + '-direct', source, block,
                              ['--params', str(control), *automation])
        if states[name]['chug'] != amount:
            raise AssertionError('Incorrect direct Chug value')
    print('Baseline complete', flush=True)
    for name, source, block, amount, automation in cases:
        legacy, _ = fixtures[amount]
        saved = work / (name + '-v7.xml')
        resaved = work / (name + '-resaved.xml')
        loaded = render(candidate, work, name + '-loaded', source, block,
                        ['--fixture-in', str(legacy), '--fixture-out', str(saved), *automation])
        reopened = render(candidate, work, name + '-reopened', source, block,
                          ['--fixture-in', str(saved), '--fixture-out', str(resaved), *automation])
        if states[name] != loaded or loaded != reopened:
            raise AssertionError(f'Effective parameters differ: {name}')
        saved_state = xml_state(saved)
        if float(saved_state[0]['chug']) != amount:
            raise AssertionError(f'Incorrect serialized Chug value: {name}')
        if saved_state != xml_state(resaved):
            raise AssertionError(f'XML roundtrip differs: {name}')
        for branch in ('direct', 'loaded', 'reopened'):
            log = (work / f'{name}-{branch}.log').read_text()
            if 'sr_check: output OK' not in log:
                raise AssertionError(f'Output length/format check failed: {name}-{branch}')
        a, b, c = (audio(work, name, branch) for branch in ('direct', 'loaded', 'reopened'))
        ab, bc = difference(a, b), difference(b, c)
        if max(ab + bc) > 1e-5:
            raise AssertionError(f'Audio difference exceeds -100 dBFS: {name}')
        peak_index = max(range(len(a)), key=lambda i: abs(a[i]))
        print(name, 'frames', len(a)//2, 'peak dBFS', round(db(abs(a[peak_index])), 4),
              'peak frame', peak_index//2, 'RMS dBFS', round(db(math.sqrt(sum(x*x for x in a)/len(a))), 4),
              'direct/loaded', ab, 'loaded/reopened', bc, flush=True)
        if name == 'S1-512-0' and abs(peak_index//2 - 48000 - 58) > 1:
            raise AssertionError('S1 dry measured latency differs')
    for name in ('S2quiet-64', 'S2loud-1024', 'DI-512'):
        for left, right in ((0, 50), (0, 100), (50, 100)):
            delta = difference(audio(work, f'{name}-{left}', 'direct'),
                               audio(work, f'{name}-{right}', 'direct'))
            print(name, left, right, 'control delta', delta, flush=True)
            if min(delta) <= 1e-5:
                raise AssertionError('Chug controls are ineffective')


if __name__ == '__main__':
    main()
