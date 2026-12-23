#!/usr/bin/env python3
"""Run from repo root: python3 .../00b-v4-nam-ir.py BASE CANDIDATE NEW_RUN_DIR."""
import hashlib
import json
from pathlib import Path
import runpy
import struct
import sys
import time
import wave
import xml.etree.ElementTree as ET

previous = runpy.run_path(str(Path(__file__).with_name('00b-v4.py')))
render, audio, difference, xml_state, db = (previous[k] for k in
    ('render', 'audio', 'difference', 'xml_state', 'db'))
S1, S2, DI = (previous[k] for k in ('S1', 'S2', 'DI'))


def main():
    baseline, candidate, work = (Path(arg).resolve() for arg in sys.argv[1:])
    work.mkdir(parents=True, exist_ok=False)
    original, direct, _, _ = previous['make_fixture'](work)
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
    legacy = ET.parse(original)
    root = legacy.getroot()
    root.find("PARAM[@id='cabALevel']").set('value', '0')
    nam_slot = root.find("NAM_SLOTS/SLOT[@channel='1']")
    nam_slot.attrib.update({'hasModel': '1', 'filePath': str(nam), 'displayName': 'test', 'gear': 'amp'})
    cab_slot = root.find("CAB_SLOTS/CAB[@index='0']")
    cab_slot.attrib.update({'isCustomIr': '1', 'builtinPreset': '3', 'filePath': str(ir),
                            'displayName': 'test', 'lastCustomIrPath': str(ir), 'lastCustomIrName': 'test'})
    fixture = work / 'derived-v4.xml'
    legacy.write(fixture, encoding='utf-8')
    for path in (baseline, candidate, nam, ir, fixture):
        print(path.name, hashlib.sha256(path.read_bytes()).hexdigest(), flush=True)
    direct_args = ['--params', str(direct), '--nam', f'1={nam}', '--ir', f'A={ir}', '--cab-preset', 'B=1']
    cases = [('S1', S1, 512, []), ('S2', S2, 64, []), ('DI', DI, 1024, []),
             ('DI-auto', DI, 64, ['--automate-env', 'ampOutput=0:0,2:-6,4:0:1'])]
    options = ['--warmup-sec', '0.25', '--print-raw-state']
    states = {}
    for name, source, block, auto in cases:
        t = time.monotonic()
        states[name] = render(baseline, work, name+'-direct', source, block,
                              [*direct_args, *options, *auto, '--fixture-out', str(work / (name+'-direct.xml'))])
        print(name, 'baseline wall sec', time.monotonic()-t, flush=True)
    for key, value in [('ampUseNam', 0), ('cabAOn', 0)]:
        render(baseline, work, 'S1-'+key, S1, 512, [*direct_args, *options, '--set', f'{key}={value}'])
        delta = difference(audio(work, 'S1', 'direct'), audio(work, 'S1', key))
        print(key, 'negative control', delta, flush=True)
        if min(delta) <= 1e-5:
            raise AssertionError('Asset inactive: '+key)
    for name, source, block, auto in cases:
        saved, resaved = (work / (name+suffix) for suffix in ('-v7.xml', '-resaved.xml'))
        t = time.monotonic()
        loaded = render(candidate, work, name+'-loaded', source, block,
                        ['--fixture-in', str(fixture), '--fixture-out', str(saved), *options, *auto])
        print(name, 'restore wall sec', time.monotonic()-t, flush=True)
        reopened = render(candidate, work, name+'-reopened', source, block,
                          ['--fixture-in', str(saved), '--fixture-out', str(resaved), *options, *auto])
        if states[name] != loaded or loaded != reopened:
            raise AssertionError((name, 'effective parameters differ', {k:(states[name][k], loaded[k], reopened[k]) for k in loaded if states[name][k] != loaded[k] or loaded[k] != reopened[k]}))
        for key in ('ampOutput', 'cabALevel', 'cabBLevel'):
            if abs(loaded[key]) > 1e-5:
                raise AssertionError((name, key, loaded[key]))
        if xml_state(saved) != xml_state(resaved):
            raise AssertionError('XML roundtrip differs')
        for tag in ('NAM_SLOTS', 'CAB_SLOTS'):
            content = ('sha256', 'fileSize')  # 24-relink adds them to a slot with a file
            # 24-names renamed the built-in cabinets: builtinPreset says which one it is
            plain = lambda slots: [{k: v for k, v in s.attrib.items() if k not in content
                                    and not (k == 'displayName' and s.get('isCustomIr') == '0')} for s in slots]
            if plain(root.find(tag)) != plain(ET.parse(saved).getroot().find(tag)):
                raise AssertionError('Slot metadata differs: ' + tag)
        raw = []
        for branch in ('direct', 'loaded', 'reopened'):
            log = (work / f'{name}-{branch}.log').read_text()
            if 'sr_check: output OK' not in log:
                raise AssertionError('Output format check failed')
            raw.append(dict(line.split('\t') for line in log.splitlines() if line.startswith('raw:')))
        count = previous['REGISTRY']['counts'][str(candidate)]
        if len(raw[1]) != count or len(raw[2]) != count:
            raise AssertionError(('Raw DSP parameter count', name, len(raw[1]), len(raw[2]), count))
        old_only = previous['old_only']
        if any(old_only(state) != old_only(raw[0]) or len(old_only(raw[0])) != 130 for state in raw) or raw[1] != raw[2]:
            raise AssertionError(('Raw DSP parameters differ', name, {k: (raw[0].get(k), raw[1].get(k), raw[2].get(k)) for k in raw[1] if raw[0].get(k) != raw[1][k] or raw[1][k] != raw[2][k]}))
        # Session saved before 04-sub-c must come back as Legacy engine with Sub Mix 0 %.
        if float(raw[1].get('raw:chugAdv_engine', 0)) != 0 or float(raw[1].get('raw:chugAdv_sub_mix', 0)) != 0:
            raise AssertionError(('Old session did not restore as Legacy / Sub Mix 0', name))
        a, b, c = (audio(work, name, branch) for branch in ('direct', 'loaded', 'reopened'))
        ab, bc = difference(a, b), difference(b, c)
        peak = max(range(len(b)), key=lambda i: abs(b[i]))
        print(name, 'frames', len(b)//2, 'peak dBFS', db(abs(b[peak])), 'peak frame', peak//2,
              'RMS dBFS', db((sum(x*x for x in b)/len(b))**.5), 'base/loaded', ab, 'loaded/reopened', bc, flush=True)
        if max(ab + bc) > 1e-5:
            raise AssertionError('Audio difference exceeds -100 dBFS: '+name)


if __name__ == '__main__':
    main()
