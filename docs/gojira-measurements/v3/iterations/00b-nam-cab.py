#!/usr/bin/env python3
"""Run from repo root: python3 .../00b-nam-cab.py BASE CANDIDATE NEW_RUN_DIR.

Project with an active NAM and cabSecOn=0 must restore with the Cab section off, whether the
asset load finishes with or without housekeeping (closed / open editor emulation)."""
import hashlib
import json
from pathlib import Path
import runpy
import struct
import sys
import wave
import xml.etree.ElementTree as ET

previous = runpy.run_path(str(Path(__file__).with_name('00b-v4.py')))
render, audio, difference, xml_state, db = (previous[k] for k in
    ('render', 'audio', 'difference', 'xml_state', 'db'))
S1, S2, DI = (previous[k] for k in ('S1', 'S2', 'DI'))


def raw_state(work, name, branch):
    log = (work / f'{name}-{branch}.log').read_text()
    if 'sr_check: output OK' not in log:
        raise AssertionError('Output format check failed: ' + name + branch)
    return dict(line[4:].split('\t') for line in log.splitlines() if line.startswith('raw:'))


def main():
    baseline, candidate, work = (Path(arg).resolve() for arg in sys.argv[1:])
    work.mkdir(parents=True, exist_ok=False)
    _, direct, _, _ = previous['make_fixture'](work)
    nam, ir = work / 'test.nam', work / 'test.wav'
    nam.write_text(json.dumps({'version': '0.5.4', 'metadata': {'loudness': -18},
                               'architecture': 'Linear', 'config': {'receptive_field': 4, 'bias': False},
                               'weights': [.85, .10, -.05, .02], 'sample_rate': 48000}))
    with wave.open(str(ir), 'wb') as f:
        f.setparams((1, 2, 48000, 0, 'NONE', 'not compressed'))
        taps = [0] * 256
        taps[0], taps[11], taps[37], taps[100] = 20000, -9000, 6000, -3000
        f.writeframes(struct.pack('<256h', *taps))
    params = json.loads(direct.read_text())
    params.update(ampOutput=0, cabALevel=0, cabBLevel=0)
    direct.write_text(json.dumps(params))
    for path in (baseline, candidate, nam, ir):
        print(path.name, hashlib.sha256(path.read_bytes()).hexdigest(), flush=True)
    load = ['--params', str(direct), '--nam', f'1={nam}', '--ir', f'A={ir}', '--cab-preset', 'B=1']
    options = ['--warmup-sec', '0.25', '--print-raw-state']
    cases = [('S1', S1, 512), ('S2', S2, 64), ('DI', DI, 1024)]

    # Defect probe: an explicit load (not a restore) turns the Cab section back on.
    render(baseline, work, 'S1-explicit-load', S1, 512, [*load, *options])
    explicit = raw_state(work, 'S1', 'explicit-load')
    print('explicit load cabSecOn raw', explicit['cabSecOn'], flush=True)
    if explicit['cabSecOn'] != '1':
        raise AssertionError('Probe inactive: explicit load must publish cabSecOn=1')

    for name, source, block in cases:
        control_xml, resaved = work / f'{name}-control.xml', work / f'{name}-resaved.xml'
        render(baseline, work, name + '-control', source, block,
               [*load, '--set', 'cabSecOn=0', *options, '--fixture-out', str(control_xml)])
        control = raw_state(work, name, 'control')
        if control['cabSecOn'] != '0' or control['ampUseNam'] != '1' or control['cabAOn'] != '1':
            raise AssertionError(('control', control['cabSecOn'], control['ampUseNam'], control['cabAOn']))
        root = ET.parse(control_xml).getroot()
        if root.find("NAM_SLOTS/SLOT[@channel='1']").get('hasModel') != '1' \
                or root.find("CAB_SLOTS/CAB[@index='0']").get('isCustomIr') != '1':
            raise AssertionError('Control state lacks slots')
        branches = {
            'closed': ['--fixture-in', str(control_xml)],
            'open': ['--fixture-in', str(control_xml), '--housekeeping-during-restore'],
        }
        for branch, extra in branches.items():
            saved = work / f'{name}-{branch}.xml'
            render(candidate, work, f'{name}-{branch}', source, block,
                   [*extra, '--fixture-out', str(saved), *options])
            render(candidate, work, f'{name}-{branch}-again', source, block,
                   ['--fixture-in', str(saved), '--fixture-out', str(resaved), *options])
            if xml_state(saved) != xml_state(resaved):
                raise AssertionError('XML roundtrip differs')
            for tag in ('NAM_SLOTS', 'CAB_SLOTS'):
                if [s.attrib for s in root.find(tag)] != [s.attrib for s in ET.parse(saved).getroot().find(tag)]:
                    raise AssertionError('Slot metadata differs: ' + tag)
            states = [raw_state(work, name, b) for b in ('control', branch, branch + '-again')]
            if len(states[1]) != previous['REGISTRY']['counts'][str(candidate)] or states[1] != states[2] \
                    or any(previous['old_only'](s) != previous['old_only'](states[0]) for s in states):
                raise AssertionError((name, branch, {k: [s.get(k) for s in states] for k in states[1]
                                                    if len({s.get(k) for s in states}) > 1}))
            a, b, c = (audio(work, name, x) for x in ('control', branch, branch + '-again'))
            ab, bc = difference(a, b), difference(b, c)
            peak = max(range(len(b)), key=lambda i: abs(b[i]))
            print(name, branch, 'cabSecOn', states[1]['cabSecOn'], 'frames', len(b)//2,
                  'peak dBFS', db(abs(b[peak])), 'control/restored', ab, 'restored/again', bc, flush=True)
            if max(ab + bc) > 1e-5:
                raise AssertionError('Audio difference exceeds -100 dBFS: ' + name + branch)
        # Negative control: Cab section on changes the sound.
        render(baseline, work, name + '-cab-on', source, block, [*load, '--set', 'cabSecOn=1', *options])
        delta = difference(audio(work, name, 'control'), audio(work, name, 'cab-on'))
        print(name, 'negative control cabSecOn=1 vs 0', delta, flush=True)
        if min(delta) <= 1e-5:
            raise AssertionError('Cab section inactive in negative control')


if __name__ == '__main__':
    main()
