"""04-chug-switch: checks next to section d of 04-sub-c-tails.py, base against candidate buzzrig_render.

    python3 04-chug-switch.py WORKDIR BASE_RENDER CANDIDATE_RENDER DI.wav     (numpy, scipy)

steady  no switch: SHA-256 of the rendered files for both engines, alone and with the full chain, blocks and rates below
alloc   --alloc-check with the engine toggled every 100 ms
level   20 switches in 20 s of DI: lowest 5 ms RMS during the 10 ms after a switch against the lower of the two steady engines
"""
import hashlib, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
import numpy as np
from scipy.io import wavfile
from scipy.signal import resample_poly

work, BASE, CAND, DI = sys.argv[1:5]
os.makedirs(work, exist_ok=True)
sr, x = wavfile.read(DI)
print('DI SHA-256', hashlib.sha256(open(DI, 'rb').read()).hexdigest(), sr, 'Hz')
x = (x[:, 0] if x.ndim > 1 else x)[:20 * sr].astype(np.float64) / (1.0 if x.dtype.kind == 'f' else np.iinfo(x.dtype).max)
wavs = {}
for r in (44100, 48000, 96000):
    y = x if r == sr else resample_poly(x, r // 300, sr // 300)
    wavs[r] = f'{work}/di{r}.wav'; wavfile.write(wavs[r], r, np.repeat(y.astype(np.float32)[:, None], 2, 1))


def render(binary, rate, block, args, i=[0]):
    i[0] += 1; out = f'{work}/o{i[0]}.wav'
    text = subprocess.run([binary, '--in', wavs[rate], '--out', out, '--block', str(block), *args], check=True, capture_output=True, text=True).stdout
    data = open(out, 'rb').read(); y = wavfile.read(out)[1][:, 0].astype(np.float64); os.remove(out)
    return hashlib.sha256(data).hexdigest(), y, text


def sets(**kv): return [a for k, v in kv.items() for a in ('--set', f'{k}={v}')]


pool = ThreadPoolExecutor(5)
cases = [('Legacy 0', ['--all-off']), ('Legacy 50', ['--all-off', *sets(chug=50)]), ('Legacy 100 full chain', sets(chug=100)),
         ('Legacy 50, Sub 50', ['--all-off', *sets(chug=50, chugAdv_sub_mix=50)]),
         ('Advanced 50', ['--all-off', *sets(chugAdv_engine=1)]), ('Advanced 80, Sub 50', ['--all-off', *sets(chugAdv_engine=1, chugAdv_chug=80, chugAdv_sub_mix=50)]),
         ('Advanced bypass', ['--all-off', *sets(chugAdv_engine=1, chugAdv_bypass=1)]), ('Advanced full chain', sets(chugAdv_engine=1))]
jobs = [(n, a, r, b, p) for n, a in cases for r in wavs for b, p in ((64, 64), (512, 512), (4096, 512))]
def same(j): return render(BASE, j[2], j[3], j[1] + ['--prepare-block', str(j[4])])[0] == render(CAND, j[2], j[3], j[1] + ['--prepare-block', str(j[4])])[0]
ok = list(pool.map(same, jobs))
print(f'steady: {sum(ok)}/{len(ok)} files identical', [(j[0], j[2], j[3]) for j, s in zip(jobs, ok) if not s])

toggle = ['--automate-env', 'chugAdv_engine=' + ','.join(f'{0.1 * k:.1f}:{k % 2}:1' for k in range(190))]
for sub in (0, 50):
    text = render(CAND, 48000, 64, ['--all-off', '--alloc-check', *sets(chug=50, chugAdv_sub_mix=sub), *toggle])[2]
    print(f'alloc, Sub {sub}:', ', '.join(l.replace('\t', ' ') for l in text.splitlines() if 'alloc_check' in l))

at = [1.03 + 0.95 * k for k in range(20)]
env = ['--automate-env', 'chugAdv_engine=0:0:1,' + ','.join(f'{t:.3f}:{(k + 1) % 2}:1' for k, t in enumerate(at))]
common = ['--all-off', *sets(chug=50, chugAdv_chug=50)]
for who, b in (('base', BASE), ('candidate', CAND)):
    leg, adv, sw = (render(b, 48000, 64, common + a)[1] for a in (sets(chugAdv_engine=0), sets(chugAdv_engine=1), env))
    rms = lambda y: 10 * np.log10(np.convolve(y ** 2, np.ones(240) / 240, 'same') + 1e-14)
    lo = np.minimum(rms(leg), rms(adv)); d = rms(sw) - lo
    dip = [d[int(t * 48000):int(t * 48000) + 1000].min() for t in at]
    print(f'level, {who}: lowest against the quieter steady engine, median {np.median(dip):.2f} dB, worst {min(dip):.2f} dB')
