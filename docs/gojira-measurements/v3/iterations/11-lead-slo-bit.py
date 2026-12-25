"""11-lead-slo: CLEAN, RHYTHM, BUZZ and the legacy LEAD (project without ampLeadLaw) are bit-exact with the base build.

python3 11-lead-slo-bit.py BASE_RENDER NEW_RENDER DI.wav WORK      needs numpy, scipy
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re, subprocess, sys
import numpy as np
from scipy.io import wavfile
from scipy.signal import resample_poly

base, new, di, work = sys.argv[1], sys.argv[2], sys.argv[3], Path(sys.argv[4])
work.mkdir(parents=True, exist_ok=True)
_, x = wavfile.read(di)
x = (x if x.ndim == 1 else x[:, 0])[8 * 48000:14 * 48000].astype(np.float64)
for sr, up, down in ((44100, 147, 160), (48000, 1, 1), (96000, 2, 1)):
    wavfile.write(work / f'in{sr}.wav', sr, resample_poly(x, up, down).astype(np.float32))


def run(exe, *args):
    r = subprocess.run([exe, '--quiet', *map(str, args)], capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError(r.stderr[-400:])


def one(case):
    ch, g, sr, block = case
    p = work / f'c{ch}-{g}-{sr}-{block}'
    args = ['--set', f'ampChannel={ch}', '--set', f'ampGain={g}', '--set', 'ampUseNam=0']
    inp = ['--in', work / f'in{sr}.wav', '--block', block]
    if ch == 2:  # the legacy law: a saved state without the marker, played by both builds
        run(base, *inp, '--out', f'{p}-0.wav', '--fixture-out', f'{p}.xml', *args)
        state = Path(f'{p}.xml').read_text()
        assert 'ampLeadLaw' in state
        Path(f'{p}.xml').write_text(re.sub(r' ampLeadLaw="[^"]*"', '', state))
        args = ['--fixture-in', f'{p}.xml']
    out = []
    for tag, exe in (('b', base), ('n', new)):
        run(exe, *inp, '--out', f'{p}-{tag}.wav', *args)
        out.append(wavfile.read(f'{p}-{tag}.wav')[1])
    ok = np.array_equal(*out) and float(np.abs(out[0]).max()) > 1e-3
    for f in work.glob(f'{p.name}*'):
        f.unlink()
    return case, ok


cases = [(c, g, sr, b) for c in range(4) for g in (3, 8) for sr in (44100, 48000, 96000) for b in (64, 512)]
with ThreadPoolExecutor(4) as pool:
    results = list(pool.map(one, cases))
bad = [c for c, ok in results if not ok]
print(f'{len(results) - len(bad)} of {len(results)} bit-exact and not silent (channel 2 = legacy LEAD)')
for c in bad:
    print('DIFFERS', c)
for f in work.glob('in*.wav'):
    f.unlink()
sys.exit(bool(bad))
