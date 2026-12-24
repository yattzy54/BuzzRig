"""11-amp-voices: projects saved by the base build sound the same in the new one, and are saved again the same.

python3 11-amp-voices-old.py BASE_RENDER NEW_RENDER DI.wav WORK      needs numpy, scipy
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
cases = [(f'amp{c}-g{g}', ['--set', f'ampChannel={c}', '--set', f'ampGain={g}', '--set', 'ampUseNam=0'], sr, b)
         for c in range(4) for g in (3, 8) for sr in (44100, 48000, 96000) for b in (64, 512, 4096)]
cases += [(f'program{p}', ['--program', str(p)], 48000, 512) for p in range(18)]
cases += [('default', [], 48000, 64), ('default', [], 48000, 33)]


def run(exe, *args):
    r = subprocess.run([exe, '--quiet', *map(str, args)], capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError(r.stderr[-400:])


def one(case):
    name, args, sr, block = case
    p = work / f'{name}-{sr}-{block}'
    state = f'{p}.xml'
    run(base, '--in', work / f'in{sr}.wav', '--out', f'{p}-0.wav', '--block', block, '--fixture-out', state, *args)
    out = []
    for tag, exe in (('b', base), ('n', new)):
        run(exe, '--in', work / f'in{sr}.wav', '--out', f'{p}-{tag}.wav', '--block', block, '--fixture-in', state, '--fixture-out', f'{p}-{tag}.xml')
        out.append((wavfile.read(f'{p}-{tag}.wav')[1], Path(f'{p}-{tag}.xml').read_bytes()))
    ok = np.array_equal(out[0][0], out[1][0]), out[0][1] == out[1][1], float(np.abs(out[0][0]).max()) > 1e-3
    for f in work.glob(f'{name}-{sr}-{block}*'):
        f.unlink()
    return name, sr, block, ok


with ThreadPoolExecutor(4) as pool:
    results = list(pool.map(one, cases))
bad = [r for r in results if not all(r[3])]
print(f'{len(results) - len(bad)} of {len(results)}: same samples, same saved state, not silent')
for r in bad:
    print('DIFFERS', r)
sys.exit(bool(bad))
