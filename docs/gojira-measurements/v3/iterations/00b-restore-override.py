#!/usr/bin/env python3
"""Run from repo root: python3 .../00b-restore-override.py BASE CANDIDATE NEW_RUN_DIR.

Race: an explicit NAM/IR load publishes atomic overrides (ampUseNam / cabSecOn / cabA/BOn). If a
project is restored on the live instance before the next performHousekeeping(), the pending override
must not beat the restored parameters (neither in the audio path nor when housekeeping writes it to
APVTS). BASE and CANDIDATE are renderers that both have --fixture-after-load; BASE is the unfixed
processor. The CANDIDATE has to match the control state and audio exactly.

Two answers are printed separately:
  defect reproduced on BASE   whether the race shows on BASE, i.e. whether this pair proves that the scenario catches it;
                              it does not change the exit code (a BASE that already has the fix is a legitimate pair);
  candidate                   the verdict.
Exit code, from the candidate only: 0 correct; 1 wrong (differs from the control, or its race run fails a render check);
2 not judged (arguments, missing files, registry contract, control or probe failed)."""
import hashlib
import json
from pathlib import Path
import runpy
import struct
import subprocess
import sys
import traceback
import wave

EXIT_GOOD, EXIT_BAD, EXIT_NOT_JUDGED = 0, 1, 2


def load_helpers():
    """Shared renderer helpers of the 00b scripts; loaded inside main() so that a failure here is 'not judged'."""
    global render, audio, difference, db, raw_state, S1, DI, make_fixture, registry_check
    previous = runpy.run_path(str(Path(__file__).with_name('00b-nam-cab.py')))
    render, audio, difference, db = (previous[k] for k in ('render', 'audio', 'difference', 'db'))
    raw_state, S1, DI = (previous[k] for k in ('raw_state', 'S1', 'DI'))
    make_fixture = previous['previous']['make_fixture']
    registry_check = previous['previous']['previous']['previous']['registry_check']


# (id, explicit NAM gear, controlled parameter, restored value, override the explicit load leaves pending)
SCENARIOS = [
    ('cab-off', 'amp', 'cabSecOn', '0', 'cabSecOn=1'),
    # 'cab-on' (amp-cab load publishing cabSecOn=0) is gone: since 05-routing-ux such a load only offers to switch the Cab off.
    ('nam-off', 'amp', 'ampUseNam', '0', 'ampUseNam=1'),
]


def main():
    if len(sys.argv) != 4:
        raise ValueError('expected BASE CANDIDATE NEW_RUN_DIR')
    baseline, candidate, work = (Path(arg).resolve() for arg in sys.argv[1:])
    load_helpers()
    cases = [('S1', S1, 512), ('DI', DI, 1024)]
    for exe in (baseline, candidate):
        usage = subprocess.run([str(exe), '--help'], capture_output=True, text=True)
        if '--fixture-after-load' not in usage.stdout + usage.stderr:
            raise ValueError(f'{exe} has no --fixture-after-load')
        registry_check(exe)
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
    baseline_errors = runs = 0

    for scenario, gear, pid, value, pending in SCENARIOS:
        # amp-cab: an explicit IR load afterwards would republish cabSecOn=1, so that case loads the NAM only.
        load = ['--params', str(direct), '--nam', f'1={nam}', '--nam-gear', gear,
                *([] if gear == 'amp-cab' else ['--ir', f'A={ir}']), '--cab-preset', 'B=1']
        for name, source, block in cases:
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
            a = audio(work, tag, 'control')
            runs += 1
            for label, exe in (('baseline', baseline), ('candidate', candidate)):
                branch = 'race-' + label
                try:
                    render(exe, work, f'{tag}-{branch}', source, block,
                           [*load, '--fixture-in', str(control_xml), '--fixture-after-load', *options])
                    state = raw_state(work, tag, branch)
                    diff = {k: (control[k], state.get(k)) for k in control if control[k] != state.get(k)}
                    delta = difference(a, audio(work, tag, branch))
                except (AssertionError, subprocess.CalledProcessError) as error:
                    if label == 'candidate':
                        failures[label] += 1
                    else:
                        baseline_errors += 1
                    print(f'{tag:14s} {label:9s} race run failed: {error}', flush=True)
                    continue
                bad = bool(diff) or max(delta) > 1e-5
                failures[label] += bad
                verdict = ('defect' if bad else 'no defect') if label == 'baseline' else ('FAIL' if bad else 'PASS')
                print(f'{tag:14s} {label:9s} {pid}={state.get(pid)} (want {value}) raw diffs {len(diff)} '
                      f'audio diff L/R {delta[0]:.3g}/{delta[1]:.3g} -> {verdict}', flush=True)
                if bad:
                    print('    ', dict(list(diff.items())[:6]), flush=True)

    found = failures['baseline']
    print(f'defect reproduced on base: {"YES" if found == runs else "PARTLY" if found else "NO"} ({found}/{runs} cases'
          + (f', {baseline_errors} not run' if baseline_errors else '') + ')')
    if found < runs:
        print('  where BASE shows no defect, a candidate PASS is not evidence that the scenario would catch it')
    wrong = failures['candidate']
    code = EXIT_BAD if wrong else EXIT_GOOD
    print(f'candidate: {"WRONG" if wrong else "CORRECT"} ({runs - wrong}/{runs} cases pass) -> exit {code}')
    return code


if __name__ == '__main__':
    try:
        sys.exit(main())
    except Exception:
        traceback.print_exc()
        print(f'candidate: NOT JUDGED -> exit {EXIT_NOT_JUDGED}', flush=True)
        sys.exit(EXIT_NOT_JUDGED)
