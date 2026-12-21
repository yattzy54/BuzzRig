#!/usr/bin/env python3
"""Run from repo root: python 04-core.py legacy RENDERER DIR; advanced SMOKE DIR; analyze RUN_DIR.
Also: supplementary RENDERER RUN_DIR pre|post.
Analysis uses NumPy/SciPy and the TC-09 helpers (no writes to reference cache).
"""
import hashlib
from pathlib import Path
import subprocess
import runpy
import sys

ROOT = Path('docs/archive')
INPUTS = {
    'di': ROOT / 'thall-chug/inputs/tc02_di.wav',
    'low': ROOT / 'thall-chug-tc05/inputs/tc05_chug_in.wav',
    'nat': ROOT / 'thall-chug-tc05/inputs/tc05_natural.wav',
    'tempo': ROOT / 'thall-chug-tc06/tempo.wav',
    's1': ROOT / 'v2/inputs/synthetic/S1.wav',
    'a01': ROOT / 'v2/ab-verification/work/in/DI_A01.wav',
}


def legacy(exe, dest):
    dest.mkdir(parents=True, exist_ok=False)
    cases = [(f'{tag}-{amount}-{block}', source, amount, block, [])
             for tag, source in INPUTS.items() for amount in (0, 50, 100)
             for block in ((64, 512, 1024) if tag in ('s1', 'a01') else (512,))]
    cases.append(('a01-auto', INPUTS['a01'], 50, 64,
                  ['--automate-env', 'chug=0:50,2:100,4:0,6:50:1']))
    for name, source, amount, block, extra in cases:
        cmd = [exe, '--all-off', '--in', str(source), '--out', str(dest / (name + '.wav')),
               '--block', str(block), '--set', f'chug={amount}', '--alloc-check',
               '--sr-check', '--print-latency', '--state-check', *extra]
        with (dest / (name + '.log')).open('w') as log:
            subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, check=True)
        print(name, flush=True)


def advanced(exe, dest):
    dest.mkdir(parents=True, exist_ok=False)
    for tag, source in INPUTS.items():
        if tag == 's1':
            continue
        for amount, cut, focus, wide in [(0, 40, 145, 0), (0.5, 40, 145, 0), (1, 40, 145, 0),
                                        (1, 40, 80, 0), (1, 40, 300, 0), (1, 40, 145, 1)]:
            name = f'{tag}-{amount}-{cut}-{focus}-{wide}'
            print(name, flush=True)
            subprocess.run([exe, '--chug-render', str(source), str(dest / (name + '.wav')),
                            str(amount), str(cut), str(focus), str(wide), '0', '512'], check=True)


def supplementary(exe, run, branch):
    fixtures = run / f'fixtures-{branch}'
    fixtures.mkdir(parents=True, exist_ok=False)
    make_fixture = runpy.run_path(str(Path(__file__).with_name('00b-chug.py')))['make_fixture']
    for amount in (0, 50, 100):
        source, _ = make_fixture(fixtures, amount)
        cmd = [exe, '--in', str(INPUTS['a01']), '--out', str(fixtures / f'fixture-{amount}.wav'),
               '--block', '512', '--fixture-in', str(source), '--fixture-out', str(fixtures / f'fixture-{amount}.xml'),
               '--state-check', '--alloc-check', '--sr-check', '--print-latency']
        with (fixtures / f'fixture-{amount}.log').open('w') as log:
            subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, check=True)
    for amount in (0, 25, 50, 75, 100):
        subprocess.run([exe, '--all-off', '--in', str(ROOT / 'thall-chug-tc09/work/tc09ph_in.wav'),
                        '--out', str(run / f'phase-{branch}-{amount}.wav'), '--set', f'chug={amount}',
                        '--block', '512', '--compensate-latency', '--quiet'], check=True)
    with (run / f'params-{branch}.txt').open('w') as log:
        subprocess.run([exe, '--print-params'], stdout=log, check=True)


def analyze(run):
    import csv
    import numpy as np
    sys.path.insert(0, str(ROOT / 'thall-chug-tc09'))
    from common9 import bp_fft, read_wav, di_events, nat_events, win_db, SR
    for name, source in INPUTS.items():
        print('input', name, hashlib.sha256(source.read_bytes()).hexdigest())
    pre, post = run / 'pre', run / 'post'
    expected = {'latency_samples': '58', 'state_check_params': '138', 'state_check_param_mismatch': '0',
                'state_check_slot_mismatch': '0', 'state_check_latency_after_prepare': '58',
                'alloc_check_probe_active': '1', 'alloc_check_new_calls': '0'}
    for path in sorted(pre.glob('*.wav')):
        a, b = read_wav(path)[1], read_wav(post / path.name)[1]
        assert np.isfinite(a).all() and np.isfinite(b).all()
        assert a.shape == b.shape
        assert np.array_equal(a, b), path
        for folder in (pre, post):
            log = (folder / path.with_suffix('.log').name).read_text()
            values = dict(line.split('\t', 1) for line in log.splitlines() if line.count('\t') == 1)
            assert all(values.get(key) == value for key, value in expected.items()), (folder, path)
            assert 'sr_check: output OK' in log
    assert len(list(pre.glob('*.wav'))) == len(list(post.glob('*.wav'))) == 31
    print('Legacy 31/31 sample-identical, state, allocation and PDC reports PASS')
    for block in (64, 512, 1024):
        x = read_wav(post / f's1-0-{block}.wav')[1][0]
        assert abs(int(np.argmax(np.abs(x))) - 48058) <= 1
    print('S1 measured PDC 58 samples, blocks 64/512/1024 PASS')
    for amount in (0, 50, 100):
        for suffix in ('wav', 'xml'):
            name = f'fixture-{amount}.{suffix}'
            assert (run / 'fixtures-pre' / name).read_bytes() == (run / 'fixtures-post' / name).read_bytes()
    print('v4 fixture 3/3 byte-identical WAV and saved XML')
    assert (run / 'params-pre.txt').read_bytes() == (run / 'params-post.txt').read_bytes()
    a, b = int((5 * 3.25 + 1.25) * SR), int((5 * 3.25 + 3.15) * SR)
    rot = np.exp(-2j * np.pi * 226 * np.arange(a, b) / SR)
    def lock(path):
        return np.mean(read_wav(path)[1][0, a:b] * rot)
    for amount in (0, 25, 50, 75, 100):
        assert np.array_equal(read_wav(run / f'phase-pre-{amount}.wav')[1],
                              read_wav(run / f'phase-post-{amount}.wav')[1])
        if amount:
            legacy_phase = np.degrees(np.angle(lock(run / f'phase-post-{amount}.wav') / lock(run / 'phase-post-0.wav')))
            ref_phase = np.degrees(np.angle(lock(ROOT / f'thall-chug-tc09/work/thall_tc09ph_c{amount:03d}.wav') /
                                           lock(ROOT / 'thall-chug-tc09/work/thall_tc09ph_c000.wav')))
            print('phase 226 Hz', amount, f'Legacy pre/post {legacy_phase:.2f} degrees', f'Thall {ref_phase:.2f} degrees')
    low = []
    with (ROOT / 'thall-chug-tc05/inputs/chug_slots.csv').open() as slots:
        for row in csv.DictReader(slots):
            s = int(float(row['start_s']) * SR)
            low.append((row['slot'], s, s + 2 * SR))
    tempo, pos = [], 0
    for bpm in (120, 180, 240):
        for level in (-30, -18):
            pos += int(0.3 * SR)
            for i in range(8):
                n = round(SR * 15 / bpm) if i != 7 else int(0.3 * SR)
                tempo.append((f'{bpm}_{level}_{i}', pos, pos + n))
                pos += n
    events = {'di': di_events(), 'low': low, 'nat': nat_events(), 'tempo': tempo}
    bands = [(20, 60), (60, 120), (20, 120), (100, 200), (120, 250), (250, 500), (1000, 5000)]
    windows = [(0, 20), (20, 100), (100, 300)]
    print('series window band N excluded | Legacy pre/post med p95 | Advanced med p95 | Advanced delta median')
    passed = total = 0
    for tag, slots in events.items():
        data = {}
        for amount in (0, 50, 100):
            ref = ROOT / f'thall-chug-tc09/work/thall_{tag}_c{amount:03d}.wav'
            print('reference', ref.name, hashlib.sha256(ref.read_bytes()).hexdigest())
            data['ref', amount] = read_wav(ref)[1][0]
            # Raw renderer PDC is 58; compare aligned samples only.
            data['legacy', amount] = read_wav(post / f'{tag}-{amount}-512.wav')[1][0, 58:]
            a = {0: 0, 50: 0.5, 100: 1}[amount]
            data['advanced', amount] = read_wav(run / 'advanced' / f'{tag}-{a}-40-145-0.wav')[1][0]
        for band in bands:
            filtered = {key: bp_fft(y, *band) for key, y in data.items()}
            for start, end in windows:
                errs, adv_delta, excluded = [[], []], [], 0
                for _, s, e in slots:
                    a = s + int(start * SR / 1000)
                    z = min(e, s + int(end * SR / 1000), len(data['legacy', 0]))
                    if z - a < 240:
                        continue
                    levels = {key: win_db(y, a, z) for key, y in filtered.items()}
                    if max(levels['legacy', 0], levels['ref', 0]) < -90.0:
                        excluded += 2
                        continue
                    for amount in (50, 100):
                        ref = levels['ref', amount] - levels['ref', 0]
                        for k, branch in enumerate(('legacy', 'advanced')):
                            delta = levels[branch, amount] - levels[branch, 0]
                            errs[k].append(abs(delta - ref))
                            if branch == 'advanced':
                                adv_delta.append(delta)
                if errs[0]:
                    metrics = [v for err in errs for v in (np.median(err), np.quantile(err, .95, method='inverted_cdf'))]
                    total += 1
                    passed += metrics[0] <= 1.0 and metrics[1] <= 3.0
                    print(tag, f'{start}-{end}', f'{band[0]}-{band[1]}', len(errs[0]), excluded,
                          *(f'{x:.2f}' for x in metrics), f'{np.median(adv_delta):.2f}')
    print(f'M1 subset Legacy {passed}/{total} PASS (same before/after)')
    print('DI variants: full-file peak / rms dBFS and 100-200 Hz delta relative to Advanced 0')
    for tag in ('di', 'low', 'nat', 'tempo', 'a01'):
        work = run / 'advanced'
        control = read_wav(work / f'{tag}-0-40-145-0.wav')[1][0]
        band0 = bp_fft(control, 100, 200)
        for path in sorted(work.glob(f'{tag}-*.wav')):
            y = read_wav(path)[1][0]
            assert len(y) == len(control) and np.isfinite(y).all()
            db = lambda x: 20 * np.log10(max(x, 1e-12))
            rms = lambda x: np.sqrt(np.mean(x*x))
            print(path.stem, f'{db(np.max(np.abs(y))):.2f}', f'{db(rms(y)):.2f}',
                  f'{db(rms(bp_fft(y, 100, 200)) / rms(band0)):.2f}')


if __name__ == '__main__':
    if sys.argv[1] == 'legacy':
        legacy(sys.argv[2], Path(sys.argv[3]))
    elif sys.argv[1] == 'advanced':
        advanced(sys.argv[2], Path(sys.argv[3]))
    elif sys.argv[1] == 'supplementary':
        supplementary(sys.argv[2], Path(sys.argv[3]), sys.argv[4])
    elif sys.argv[1] == 'analyze':
        analyze(Path(sys.argv[2]))
    else:
        raise SystemExit(__doc__)
