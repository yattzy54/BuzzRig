#!/usr/bin/env python3
"""Run from repo root: python3 .../00b-v4.py BASE CANDIDATE NEW_RUN_DIR."""
import base64
import csv
import hashlib
import json
import math
from pathlib import Path
import re
import runpy
import shutil
import sys
import xml.etree.ElementTree as ET

FIXTURES = Path(__file__).resolve().parent
previous = runpy.run_path(str(FIXTURES / '00b-chug.py'))
render, audio, difference, xml_state, db = (previous[k] for k in
    ('render', 'audio', 'difference', 'xml_state', 'db'))
S1, S2, DI = (previous[k] for k in ('S1', 'S2', 'DI'))
REGISTRY, old_only = previous['REGISTRY'], previous['old_only']
PROJECT = Path('docs/archive/v2/ab-verification/BuzzRig-vs-Gojira-AB.RPP')


def make_fixture(work):
    copy = work / PROJECT.name
    shutil.copyfile(PROJECT, copy)
    chunks = re.findall(r'<VST "VST3: BuzzRig[^\n]*\n(.*?)\n\s*>', copy.read_text(), re.S)
    if len(chunks) != 1:
        raise AssertionError('Expected exactly one saved VST3 state')
    blob = b''.join(base64.b64decode(line.strip(), validate=True) for line in chunks[0].splitlines())
    end_tag = b'</BUZZRIG_STATE>'
    xml = blob[blob.index(b'<BUZZRIG_STATE'):blob.index(end_tag) + len(end_tag)]
    legacy = work / 'actual-v4.xml'
    xml = previous['law_marked_bytes'](xml)   # archived v4 has no law markers; see 00b-od-drt.py
    legacy.write_bytes(xml)
    root = ET.fromstring(xml)
    if root.attrib['t3kStateVersion'] != '4':
        raise AssertionError('Expected authentic v4 state')
    params = {e.attrib['id']: float(e.attrib['value']) for e in root.findall('PARAM')}
    for key, value in {'ampSecOn': 1, 'ampChannel': 1, 'ampUseNam': 1,
                       'cabSecOn': 1, 'cabAOn': 1, 'cabBOn': 1}.items():
        if params[key] != value:
            raise AssertionError((key, params[key], value))
    cabs = root.find('CAB_SLOTS')
    if [(c.get('index'), c.get('isCustomIr'), c.get('builtinPreset')) for c in cabs] != [('0','0','2'), ('1','0','1')]:
        raise AssertionError('Unexpected IR slots')
    if [(n.get('channel'), n.get('hasModel')) for n in root.find('NAM_SLOTS')] != [(str(i),'0') for i in range(4)]:
        raise AssertionError('Unexpected NAM slots')
    # Independent control from the calibration report amp-level.md.
    defaults = {row['id']: float(row['default']) for row in
                csv.DictReader((FIXTURES / '00a-params.tsv').read_text().splitlines(), delimiter='\t')}

    def write_direct(path, values):
        # APVTS restore skips approximately equal defaults. Explicitly writing them
        # through the host setter can move the DSP value by a float rounding step.
        # Preserve constructor defaults when the archived value is within float precision.
        path.write_text(json.dumps({key: value for key, value in values.items()
                                    if not math.isclose(value, defaults[key],
                                                        rel_tol=1e-7, abs_tol=1e-6)}, indent=2))

    raw = work / 'uncompensated.json'
    write_direct(raw, params)
    # Keep untouched values in their original serialized representation.
    root.set('t3kStateVersion', '7')
    values = {e.attrib['id']: e for e in root.findall('PARAM')}
    for key in ('cabALevel', 'cabBLevel'):
        values[key].set('value', str(params[key] + 2.5))
    ET.SubElement(root, 'PARAM', id='ampOutput', value='10')
    ET.SubElement(root, 'PARAM', id='eqMode', value='0')
    independent = work / 'independent-v7.xml'
    ET.ElementTree(root).write(independent, encoding='utf-8')
    params.update(ampOutput=10, cabALevel=2.5, cabBLevel=0, eqMode=0)
    direct = work / 'direct.json'
    write_direct(direct, params)
    for path in (copy, legacy, S1, S2, DI):
        print(path.name, hashlib.sha256(path.read_bytes()).hexdigest(), flush=True)
    return legacy, direct, raw, independent


def main():
    baseline, candidate, work = (Path(arg).resolve() for arg in sys.argv[1:])
    work.mkdir(parents=True, exist_ok=False)
    legacy, direct, raw, independent = make_fixture(work)
    cases = [('S1', S1, 512, []), ('S2', S2, 64, []), ('DI', DI, 512, []),
             ('DI-auto', DI, 64, ['--automate-env', 'ampOutput=0:10,2:0,4:10:1'])]
    warmup = ['--warmup-sec', '0.25']
    controls = {}
    for name, source, block, auto in cases:
        controls[name] = render(baseline, work, name+'-direct', source, block,
                                ['--params', str(direct), *warmup, *auto])
    render(baseline, work, 'DI-raw', DI, 512, ['--params', str(raw), *warmup])
    delta = difference(audio(work, 'DI', 'direct'), audio(work, 'DI', 'raw'))
    print('Without compensation delta L/R', delta, flush=True)
    if min(delta) <= 1e-5:
        raise AssertionError('Compensation must affect the signal')
    failures = []
    for name, source, block, auto in cases:
        diagnostic = ['--print-raw-state', *warmup, *auto]
        direct_state = render(candidate, work, name+'-direct-current', source, block,
                              ['--params', str(direct), *diagnostic])
        independent_state = render(candidate, work, name+'-independent', source, block,
                                   ['--fixture-in', str(independent), *diagnostic])
        saved = work / (name+'-v7.xml')
        resaved = work / (name+'-resaved.xml')
        loaded = render(candidate, work, name+'-loaded', source, block,
                        ['--fixture-in', str(legacy), '--fixture-out', str(saved), *diagnostic])
        reopened = render(candidate, work, name+'-reopened', source, block,
                          ['--fixture-in', str(saved), '--fixture-out', str(resaved), *diagnostic])
        if controls[name] != loaded or loaded != reopened or independent_state != loaded or direct_state != loaded:
            raise AssertionError((name, {k: (controls[name][k], loaded[k], reopened[k]) for k in loaded if controls[name][k] != loaded[k] or loaded[k] != reopened[k]}))
        for key, expected in {'ampOutput': 10, 'cabALevel': 2.5, 'cabBLevel': 0}.items():
            if abs(loaded[key] - expected) > 1e-5:
                raise AssertionError((key, loaded[key], expected))
        if xml_state(saved) != xml_state(resaved):
            raise AssertionError('XML roundtrip differs')
        old = ET.parse(legacy).getroot()
        new = ET.parse(saved).getroot()
        for tag in ('NAM_SLOTS', 'CAB_SLOTS'):
            # 24-names renamed the built-in cabinets: builtinPreset says which one it is
            plain = lambda slots: [{k: v for k, v in s.attrib.items() if not (k == 'displayName' and s.get('isCustomIr') == '0')} for s in slots]
            if plain(old.find(tag)) != plain(new.find(tag)):
                raise AssertionError('Slot metadata differs: ' + tag)
        raw_states = []
        for branch in ('direct', 'direct-current', 'independent', 'loaded', 'reopened'):
            log = (work / f'{name}-{branch}.log').read_text()
            if 'sr_check: output OK' not in log:
                raise AssertionError('Output length/format check failed')
            if branch != 'direct':
                raw_states.append(dict(line.split('\t') for line in log.splitlines()
                                       if line.startswith('raw:')))
        if len(raw_states[0]) != previous['REGISTRY']['counts'][str(candidate)] or any(state != raw_states[0] for state in raw_states):
            raise AssertionError('Raw DSP parameters differ: ' + name)
        a, control, b, c = (audio(work, name, branch) for branch in ('direct', 'independent', 'loaded', 'reopened'))
        ab, cb, bc = difference(a, b), difference(control, b), difference(b, c)
        current = difference(a, audio(work, name, 'direct-current'))
        peak = max(range(len(b)), key=lambda i: abs(b[i]))
        print(name, 'frames', len(b)//2, 'peak dBFS', db(abs(b[peak])),
              'peak frame', peak//2, 'RMS dBFS', db((sum(x*x for x in b)/len(b))**0.5),
              'base/current direct', current, 'direct/loaded', ab,
              'independent/loaded', cb, 'loaded/reopened', bc, flush=True)
        if max(current + ab + cb + bc) > 1e-5:
            failures.append(name)
    if failures:
        raise AssertionError('Audio difference exceeds -100 dBFS: ' + ', '.join(failures))


if __name__ == '__main__':
    main()
