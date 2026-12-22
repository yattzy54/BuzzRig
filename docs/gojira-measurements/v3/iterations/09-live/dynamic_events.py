"""09-live: python3 -I dynamic_events.py buzzrig_render splice_cli NEW_DIRECTORY"""
import array
import hashlib
import os
from pathlib import Path
import subprocess
import sys

render, cli, work = map(Path, sys.argv[1:])
work.mkdir(parents=True)
os.environ['REGRESS_SCRATCH'] = str(work.resolve())
sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[4] / 'archive/regression'))
import regress as R


def fingerprint(path):
    print(path, hashlib.sha256(path.read_bytes()).hexdigest())


def audio(path):
    return subprocess.check_output(['ffmpeg', '-v', 'error', '-i', str(path), '-f', 'f32le', '-'])


def inspect_event(event, metric, features, trace, broadband):
    t = event['t']
    starts = [t]
    for key in ('ref', 'cand'):
        lag = event[key] if event[key] is not None else metric['lag_' + key]
        starts.append(t + round(lag))
    peaks = [R.reattacks(f, s) for f, s in zip(features, starts)]
    extra_ref = [p for p in peaks[1] if all(abs(p-q) > 3 for q in peaks[0])]
    print('starts ms', starts, 'peaks ms', peaks, 'extra ref', extra_ref)
    for p in event['extra_cand_at']:
        u = starts[2] + p
        i = 48 * u + 58  # 48 kHz, renderer compensates 58 samples
        jumps = [(round((n-58)/48, 2), round((n-trace[n-1])/48, 2),
                  round((n-trace[n])/48, 2))
                 for n in range(48 * (starts[2]-5) + 58, i+1)
                 if abs(trace[n] - trace[n-1]) > 2]
        source = (i - trace[i])/48
        main = max(features[2][starts[2]-2:starts[2]+8])
        print('HF', [round(features[2][k], 5) for k in range(u-1, u+2)],
              'broadband reattacks', R.reattacks(broadband, starts[2]))
        print(f'  live {u} ms (+{p}), {features[2][u]-main:+.1f} dB vs main, '
              f'cur source {source:.2f} ms, jumps (time, source before, after) {jumps}')


inp = R.G / 'dynamic.wav'
for path in (render, cli, inp):
    fingerprint(path)
for st in (2, -2):
    ref = R.G / 'raw' / f'dynamic_transpose_{st}.flac'
    fingerprint(ref)
    outputs = []
    for block in (64, 512):
        out = work / f'{st}_{block}.wav'
        subprocess.run([str(render), '--in', str(inp), '--out', str(out), '--all-off',
                        '--block', str(block), '--tail-sec', '0', '--compensate-latency',
                        '--quiet', '--set', 'chug=0', '--set', f'transpose={st}',
                        '--set', 'pitchHq=0'], check=True)
        outputs.append(audio(out))
        fingerprint(out)
    if outputs[0] != outputs[1]:
        raise ValueError('64 and 512 differ')
    traced = work / f'{st}_cli.wav'
    trace_file = work / f'{st}.f32'
    subprocess.run([str(cli), str(inp), str(traced), str(st), 'block=512'],
                   env=dict(os.environ, SPLICE_TRACE=str(trace_file)), check=True)
    trace = array.array('f', trace_file.read_bytes())
    diff = max(abs(a-b) for a, b in zip(R.decode_first(out), R.decode_first(traced)))
    print('64 = 512, CLI L max diff', diff)
    if diff > 1e-5 or len(trace) < 16 * 48000:
        raise ValueError('CLI trace cannot be used for this render')
    features = [R.di_features(path) for path in (inp, ref, out)]
    metric = R.di_compare(*features)
    print(metric['env'], 'onsets', metric['n_onsets'], 'extras/min',
          metric['double_ref_pm'], metric['double_cand_pm'])
    for event in metric['onsets']:
        if event['extra_cand'] or event['extra_ref']:
            inspect_event(event, metric, [f[metric['env']] for f in features], trace, features[2]['bb_db'])
    expected = {2: (3, 8), -2: (1, 2)}
    if (metric['extra_ref'], metric['extra_cand']) != expected[st]:
        raise ValueError(f'Unexpected TransposeDI counts for {st:+d}')
