"""13-fx-tails: projects saved by the base build sound the same in the new one while the time effects go off and on, and are saved again the same.

python3 13-fx-tails-old.py BASE_RENDER NEW_RENDER DI.wav WORK      needs numpy, scipy
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess, sys
import numpy as np
from scipy.io import wavfile
from scipy.signal import resample_poly

base, new, di, work = sys.argv[1], sys.argv[2], sys.argv[3], Path(sys.argv[4])
work.mkdir(parents=True, exist_ok=True)
_, x = wavfile.read(di)
x = (x if x.ndim == 1 else x[:, 0])[8 * 48000:14 * 48000].astype(np.float64)
for sr, up, down in ((44100, 147, 160), (48000, 1, 1), (96000, 2, 1)):
    wavfile.write(work / f'in{sr}.wav', sr, resample_poly(x, up, down).astype(np.float32))

FX = {'dly': 'dlyOn', 'rdl': 'rdlOn', 'rev': 'revOn', 'shimmer': 'shimmerOn'}
SWITCH = '0:1:1,1.5:0:1,2.2:1:1,3.0:0:1,3.004:1:1,4.5:0:1'  # off, on 0.7 s later, a bounce of 4 ms, off to the end
ON = {i: ['--set', f'{i}=1'] for i in FX.values()}
cases = [(f'{n}-button', ON[i], [f'{i}={SWITCH}'], sr, b) for n, i in FX.items() for sr in (44100, 48000, 96000) for b in (64, 512)]
every = sum(ON.values(), [])
cases += [(f'all-section{p}', every + ['--set', f'dlyPingPong={p}', '--set', 'dlyDuck=60', '--set', 'revDuck=40'], [f'postFxSecOn={SWITCH}'], sr, b)
          for p in (0, 1) for sr in (44100, 48000, 96000) for b in (64, 512)]
cases += [(f'revMode{m}', ON['revOn'] + ['--set', f'revMode={m}'], [f'revOn={SWITCH}'], 48000, 256) for m in range(4)]
cases += [('freeze', ON['shimmerOn'], ['shimmerFreeze=0:0:1,1:1:1,2.6:0:1,3.5:1:1', f'shimmerOn={SWITCH}'], 48000, 256)]
cases += [('boost', ON['dlyOn'] + ['--set', 'boostOn=1'], [f'dlyOn={SWITCH}'], 48000, 256)]
cases += [(f'program{p}', ['--program', str(p)] + every, [f'{i}={SWITCH}' for i in FX.values()], 48000, 512) for p in range(18)]


def run(exe, *args):
    r = subprocess.run([exe, '--quiet', *map(str, args)], capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError(r.stderr[-400:])


def one(case):
    name, args, moves, sr, block = case
    p = work / f'{name}-{sr}-{block}'
    state = f'{p}.xml'
    moves = sum((['--automate-env', m] for m in moves), [])
    io = ['--in', work / f'in{sr}.wav', '--block', block, '--tail-sec', 2]
    run(base, *io, '--out', f'{p}-0.wav', '--fixture-out', state, *args)
    old = 'fxTailLaw' not in Path(state).read_text()
    out = []
    for tag, exe, extra in (('b', base, moves), ('n', new, moves), ('s', new, [])):
        run(exe, *io, '--out', f'{p}-{tag}.wav', '--fixture-in', state, '--fixture-out', f'{p}-{tag}.xml', *extra)
        out.append((wavfile.read(f'{p}-{tag}.wav')[1], Path(f'{p}-{tag}.xml').read_bytes()))
    ok = old, np.array_equal(out[0][0], out[1][0]), out[0][1] == out[1][1], not np.array_equal(out[1][0], out[2][0])
    for f in work.glob(f'{name}-{sr}-{block}*'):
        f.unlink()
    return name, sr, block, ok


with ThreadPoolExecutor(4) as pool:
    results = list(pool.map(one, cases))
bad = [r for r in results if not all(r[3])]
print(f'{len(results) - len(bad)} of {len(results)}: unmarked, same samples, same saved state, the switches are heard')
for r in bad:
    print('DIFFERS (unmarked, samples, state, heard)', r)
sys.exit(bool(bad))
