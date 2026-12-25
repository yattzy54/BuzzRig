"""11-lead-alias: base against candidate build.

python3 11-lead-alias.py BASE_RENDER NEW_RENDER WORK [NAM_DIR]      needs numpy, scipy, the DI of the main checkout

1. CLEAN, RHYTHM, BUZZ, a NAM model in every channel and LEAD up to Gain 5 are bit-exact; LEAD above 5 differs.
2. Loudness shift of LEAD (LUFS-I, mean of four DI) at Gain 3, 5, 8, 10.
3. The pairs of amps (card 11-amp-apart): tone RMS over 21 thirds 80 Hz - 8 kHz without the mean, six control signals.
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import glob, subprocess, sys
import numpy as np
from scipy.io import wavfile
from scipy.signal import lfilter, resample_poly, welch

base, new, work = sys.argv[1], sys.argv[2], Path(sys.argv[3])
nam_dir = sys.argv[4] if len(sys.argv) > 4 else '/Volumes/yattzy/NAM_2'
model = glob.glob(f'{nam_dir}/**/VA S100 OD G5*.nam', recursive=True)[0]
DI = '/Volumes/yattzy/ReaperProjects/Pitch/docs/archive/v2/ab-verification/work/in/DI_%s.wav'
work.mkdir(parents=True, exist_ok=True)
SR = 48000


def di(name):
    x = wavfile.read(DI % name)[1]
    x = x.astype(np.float64) / (1 if x.dtype.kind == 'f' else np.iinfo(x.dtype).max)
    return x if x.ndim == 1 else x[:, 0]


def render(exe, x, tag, args, sr=SR, block=512):
    i, o = work / f'{tag}-in.wav', work / f'{tag}.wav'
    wavfile.write(i, sr, x.astype(np.float32))
    amp = ['--all-off', '--set', 'ampSecOn=1', '--set', 'gateThresh=-96', '--block', str(block), '--compensate-latency', '--quiet']
    for k in ('ampBass', 'ampMid', 'ampTreble', 'ampPresence', 'ampDepth', 'ampMaster'):
        amp += ['--set', k + '=5']
    r = subprocess.run([exe, '--in', i, '--out', o, *amp, *args], capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError(r.stderr[-400:])
    y = wavfile.read(o)[1].astype(np.float64)
    i.unlink(), o.unlink()
    return y


def builtin(channel, gain):
    return ['--set', f'ampChannel={channel}', '--set', 'ampUseNam=0', '--set', f'ampGain={gain}', '--set', 'ampOutput=-6']


def nam(channel, gain):
    return ['--set', f'ampChannel={channel}', '--set', 'ampUseNam=1', '--set', f'ampGain={gain}', '--nam', f'{channel}={model}']


def bit(case):
    kind, ch, g, sr, block = case
    x = di('A04')[8 * SR:14 * SR]
    if sr != SR:
        x = resample_poly(x, *{44100: (147, 160), 96000: (2, 1)}[sr])
    tag = 'b%s%d-%d-%d-%d' % case
    args = (builtin if kind == 'amp' else nam)(ch, g)
    a, b = render(base, x, tag + 'b', args, sr, block), render(new, x, tag + 'n', args, sr, block)
    return case, np.array_equal(a, b), float(np.abs(a).max())


Kb = [([1.53512485958697, -2.69169618940638, 1.19839281085285], [1, -1.69065929318241, .73248077421585]),
      ([1, -2, 1], [1, -1.99004745483398, .99007225036621])]


def lufs(y):  # stereo
    z = 0
    for c in range(y.shape[1]):
        v = y[:, c]
        for b, a in Kb:
            v = lfilter(b, a, v)
        s = SR // 10
        q = np.concatenate([[0], np.cumsum(v * v)])
        st = np.arange(0, len(v) - 4 * s + 1, s)
        z = z + (q[st + 4 * s] - q[st]) / (4 * s)
    l = -.691 + 10 * np.log10(z + 1e-20)
    k = l > -70
    return float(-.691 + 10 * np.log10(z[k & (l > -.691 + 10 * np.log10(z[k].mean()) - 10)].mean()))


FC = 1000 * 2.0 ** (np.arange(-11, 10) / 3)


def thirds(x):
    f, p = welch(x, SR, nperseg=8192)
    return np.array([10 * np.log10(p[(f >= c / 2 ** (1 / 6)) & (f < c * 2 ** (1 / 6))].sum() + 1e-20) for c in FC])


def control():  # the six signals of the reports: 8 loudest seconds of a DI
    out = []
    for name, gain in (('A01', 0), ('A02', 0), ('A06', 0), ('B02', 0), ('A01', 6), ('A06', -10)):
        x = di(name)
        s = SR // 10
        e = np.convolve(x ** 2, np.ones(s), 'same')[::s]
        i = int(np.convolve(e, np.ones(80), 'valid').argmax()) * s
        v = x[i:i + 8 * SR].copy()
        n = int(.005 * SR)
        v[:n] *= np.linspace(0, 1, n)
        v[-n:] *= np.linspace(1, 0, n)
        out.append(v * 10 ** (gain / 20))
    return out


with ThreadPoolExecutor(4) as pool:
    cases = [('amp', c, g, sr, b) for c in range(4) for g in (3, 5, 8, 10) for sr in (44100, 48000, 96000) for b in (64, 512)]
    cases += [('nam', c, g, sr, 512) for c in range(4) for g in (5,) for sr in (44100, 48000, 96000)]
    res = list(pool.map(bit, cases))
    lead = [r for r in res if r[0][0] == 'amp' and r[0][1] == 2 and r[0][2] > 5]
    same = [r for r in res if r not in lead]
    print('CLEAN, RHYTHM, BUZZ, NAM, LEAD at Gain 3 and 5 bit-exact and not silent: %d of %d' % (sum(r[1] and r[2] > 1e-3 for r in same), len(same)))
    print('built-in LEAD at Gain 8 and 10 differs: %d of %d' % (sum(not r[1] for r in lead), len(lead)))

    for gain in (3, 5, 8, 10):
        v = []
        for exe in (base, new):
            v.append([lufs(y) for y in pool.map(lambda d: render(exe, di(d)[5 * SR:20 * SR], f'l{d}', builtin(2, gain)), ('A01', 'A04', 'B01', 'B02'))])
        d = np.array(v[1]) - np.array(v[0])
        print('LEAD loudness Gain %g: %.3f -> %.3f LUFS, shift %+.3f (per DI %+.3f..%+.3f)' % (gain, np.mean(v[0]), np.mean(v[1]), np.mean(d), d.min(), d.max()))

    signals = control()
    for gain in (3, 5, 8):
        t = {}
        for key, exe, ch in (('RHYTHM', base, 1), ('BUZZ', base, 3), ('LEAD base', base, 2), ('LEAD new', new, 2)):
            t[key] = list(pool.map(lambda k: thirds(render(exe, signals[k], f't{ch}-{k}', builtin(ch, gain))[:, 0]), range(len(signals))))
        for other in ('RHYTHM', 'BUZZ'):
            v = []
            for key in ('LEAD base', 'LEAD new'):
                d = [a - b for a, b in zip(t[key], t[other])]
                v.append(np.mean([np.sqrt(np.mean((e - e.mean()) ** 2)) for e in d]))
            print('LEAD-%-6s Gain %g: %.3f -> %.3f dB' % (other, gain, *v))
