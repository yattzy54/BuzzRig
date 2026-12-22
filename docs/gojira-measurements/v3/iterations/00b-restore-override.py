#!/usr/bin/env python3
"""Run from repo root: python3 .../00b-restore-override.py BASE CANDIDATE NEW_RUN_DIR.

Race: an explicit NAM/IR load publishes atomic overrides (ampUseNam / cabSecOn / cabA/BOn). If a
project is restored on the live instance before the next performHousekeeping(), the pending override
must not beat the restored parameters (neither in the audio path nor when housekeeping writes it to
APVTS). BASE and CANDIDATE are renderers that both have --fixture-after-load; BASE is the unfixed
processor. The script prints the BASE result as the defect baseline (FAIL expected) and requires the
CANDIDATE to match the control state and audio exactly."""
import hashlib
import json
from pathlib import Path
import runpy
import struct
import sys
import wave

previous = runpy.run_path(str(Path(__file__).with_name('00b-nam-cab.py')))
render, audio, difference, db = (previous[k] for k in ('render', 'audio', 'difference', 'db'))
raw_state, S1, DI = (previous[k] for k in ('raw_state', 'S1', 'DI'))
make_fixture = previous['previous']['make_fixture']

# (id, explicit NAM gear, controlled parameter, restored value, override the explicit load leaves pending)
SCENARIOS = [
    ('cab-off', 'amp', 'cabSecOn', '0', 'cabSecOn=1'),
    # 'cab-on' (amp-cab load publishing cabSecOn=0) is gone: since 05-routing-ux such a load only offers to switch the Cab off.
    ('nam-off', 'amp', 'ampUseNam', '0', 'ampUseNam=1'),
]
CASES = [('S1', S1, 512), ('DI', DI, 1024)]


def main():
    baseline, candidate, work = (Path(arg).resolve() for arg in sys.argv[1:])
    work.mkdir(parents=True, exist_ok=False)
    _, direct, _, _ = make_fixture(work)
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
    options = ['--warmup-sec', '0.25', '--print-raw-state']
    failures = {'baseline': 0, 'candidate': 0}

    for scenario, gear, pid, value, pending in SCENARIOS:
        # amp-cab: an explicit IR load afterwards would republish cabSecOn=1, so that case loads the NAM only.
        load = ['--params', str(direct), '--nam', f'1={nam}', '--nam-gear', gear,
                *([] if gear == 'amp-cab' else ['--ir', f'A={ir}']), '--cab-preset', 'B=1']
        for name, source, block in CASES:
            tag = f'{scenario}-{name}'
            control_xml = work / f'{tag}-control.xml'
            render(baseline, work, f'{tag}-control', source, block,
                   [*load, '--set', f'{pid}={value}', *options, '--fixture-out', str(control_xml)])
            control = raw_state(work, tag, 'control')
            if control[pid] != value:
                raise AssertionError(('control', tag, pid, control[pid]))
            # Probe: the same explicit load without --set leaves the opposite value pending.
            render(baseline, work, f'{tag}-explicit', source, block, [*load, *options])
            if raw_state(work, tag, 'explicit')[pid] == value:
                raise AssertionError('Probe inactive: explicit load must publish ' + pending)
            for label, exe in (('baseline', baseline), ('candidate', candidate)):
                branch = 'race-' + label
                render(exe, work, f'{tag}-{branch}', source, block,
                       [*load, '--fixture-in', str(control_xml), '--fixture-after-load', *options])
                state = raw_state(work, tag, branch)
                diff = {k: (control[k], state[k]) for k in control if control[k] != state.get(k)}
                a, b = audio(work, tag, 'control'), audio(work, tag, branch)
                delta = difference(a, b)
                bad = bool(diff) or max(delta) > 1e-5
                failures[label] += bad
                print(f'{tag:14s} {label:9s} {pid}={state[pid]} (want {value}) raw diffs {len(diff)} '
                      f'audio diff L/R {delta[0]:.3g}/{delta[1]:.3g} -> {"FAIL" if bad else "PASS"}', flush=True)
                if bad and label == 'baseline':
                    print('    ', dict(list(diff.items())[:6]), flush=True)
    print('summary baseline failures', failures['baseline'], 'candidate failures', failures['candidate'])
    if failures['baseline'] == 0:
        raise AssertionError('Defect not reproduced on baseline: nothing to fix, test is not a regression test')
    if failures['candidate']:
        raise AssertionError('Candidate still lets a pending override beat restored state')


if __name__ == '__main__':
    main()
