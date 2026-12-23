"""Measure the SUB increment against the actual output with SUB off, without changing PDC.
Requires NumPy. Run in order:
python3 21-sub-oct.py BUZZRIG_RENDER ARCHIVE_V2 NEW_DIR
python3 21-sub-oct.py windows NEW_DIR
python3 21-sub-oct.py verify BUZZRIG_RENDER ARCHIVE_V2 NEW_DIR
"""
import csv
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import sys

import numpy as np


def read_output(path):
    """Read JUCE's 32-bit stereo WAV, including ancillary RIFF chunks."""
    raw = path.read_bytes()
    if raw[:4] != b'RIFF' or raw[8:12] != b'WAVE':
        raise ValueError(path)
    pos = 12
    fmt = None
    while pos + 8 <= len(raw):
        kind, size = struct.unpack_from('<4sI', raw, pos)
        pos += 8
        if kind == b'fmt ':
            fmt = struct.unpack_from('<HHIIHH', raw, pos)
            if fmt[0] == 0xfffe and size >= 40:
                fmt = (struct.unpack_from('<I', raw, pos + 24)[0], *fmt[1:])
            if fmt != (3, 2, 48000, 384000, 8, 32):
                raise ValueError(fmt)
        if kind == b'data' and fmt:
            return np.frombuffer(raw, '<f4', size // 4, pos).astype(float).reshape(-1, 2)
        pos += size + size % 2
    raise ValueError(path)


def db(x):
    return 20 * np.log10(max(x, 1e-12))


def band(x):
    # Zero-pad to power of two. Parseval for stereo RMS, positive frequencies only.
    n = 1 << (len(x) - 1).bit_length()
    f = np.fft.rfftfreq(n, 1 / 48000)
    return np.fft.rfft(x, n, axis=0)[(f >= 20) & (f <= 120)] / np.sqrt(n * len(x))


def measure(source, chain, octaves, block, sub, limiter=None):
    out = work / f'{source.stem}-{chain}-{octaves}-{block}-{sub}.wav'
    if limiter is not None:
        out = out.with_name(f'check-limiter-{limiter}.wav')
        if out.exists():
            raise FileExistsError(out)
    dry, one, two = modes[octaves]
    sets = dict(pitchSecOn=1, secPitchOn=1, octOn=int(octaves != 'off'),
                octDry=dry, oct1=one, oct2=two, subLevel=sub, outputGain=-18, limOn=0)
    if limiter is not None:
        sets.update(outputGain=0, limOn=limiter, limCeiling=-1)
    args = [render, '--in', source, '--out', out, '--block', str(block),
            '--quiet', '--sr-check', '--print-latency', '--warmup-sec', '0.2']
    if chain == 'direct':
        args += ['--all-off']
    else:
        sets.update(ampChannel=2, ampUseNam=0)
    for k, v in sets.items():
        args += ['--set', f'{k}={v}']
    result = subprocess.run(args, check=True, stdout=subprocess.PIPE, text=True, env=env)
    latency = next(int(s.split()[1]) for s in result.stdout.splitlines() if s.startswith('latency_samples'))
    samples = read_output(out)
    if limiter is not None:
        return latency, samples
    if not np.max(np.abs(samples)) < .89:
        raise ValueError(f'nonlinear or non-finite output: {out}')
    return latency, samples * 10**(18 / 20)


def series(source, chain, octaves, block):
    latency, base = measure(source, chain, octaves, block, 0)
    a = band(base)
    ra = np.linalg.norm(a)
    for level in ([100, 50] if octaves == 'max' else [100]):
        other, mix = measure(source, chain, octaves, block, level)
        if other != latency:
            raise ValueError('SUB changed PDC')
        delta = mix - base
        if level == 100:
            full = delta
        error = db(np.abs(delta - full * .5).max()) if level == 50 else None
        b = band(delta)
        rb = np.linalg.norm(b)
        if min(ra, rb) <= 1e-9:
            raise ValueError('empty band')
        cross = np.sum(a.conj() * b) / (ra * rb)
        rms = np.linalg.norm(a + b)
        i, c = np.unravel_index(np.abs(mix).argmax(), mix.shape)
        peak = db(abs(mix[i, c]))
        yield [source.stem, chain, octaves, block, level, latency,
               db(ra), db(rb), db(rms), db(rms / ra), np.angle(cross, deg=True),
               abs(cross), cross.real, db(np.abs(base).max()), peak, -1-peak,
               i / 48000, 'LR'[c], error]


def windows(folder):
    """Check cancellation within active DI passages using complete 200 ms windows."""
    n = 9600
    hann = np.hanning(n)[:, None]

    def stft(samples):
        # 5 Hz spacing, inclusive bins 20 to 120 Hz, stereo RMS.
        return np.array([np.fft.rfft(hann * samples[i:i+n], axis=0)[4:25]
                         for i in range(0, len(samples)-n+1, n//2)]) / np.sqrt(n * np.sum(hann**2))

    with (folder / 'windows.csv').open('x', newline='') as stream:
        writer = csv.writer(stream)
        writer.writerow(['file', 'start_s', 'base_db', 'sub_db', 'gain_db', 'rho'])
        for path in sorted(folder.glob('DI_*-100.wav')):
            ref = path.with_name(path.name.removesuffix('100.wav') + '0.wav')
            base = read_output(ref)
            a = stft(base * 10**(18 / 20))
            b = stft((read_output(path) - base) * 10**(18 / 20))
            for i, (x, y) in enumerate(zip(a, b)):
                ra, rb = np.linalg.norm(x), np.linalg.norm(y)
                if min(db(ra), db(rb)) < -70:
                    continue
                writer.writerow([path.stem, i / 10, db(ra), db(rb), db(np.linalg.norm(x+y) / ra),
                                 np.sum(x.conj() * y).real / (ra * rb)])


if sys.argv[1] == 'windows':
    windows(Path(sys.argv[2]))
    sys.exit(0)

verify = sys.argv[1] == 'verify'
render, archive, work = (Path(s).resolve() for s in sys.argv[2 if verify else 1:])
if not verify:
    work.mkdir()
    (work / 'Library/Caches').mkdir(parents=True)
env = dict(os.environ, HOME=str(work), CFFIXED_USER_HOME=str(work), TMPDIR=str(work)+'/')
sources = [archive / 'inputs/synthetic/S1.wav'] + [
    archive / f'ab-verification/work/in/DI_{name}.wav' for name in ('A01', 'B01')]
modes = {'off': (100, 0, 0), 'normal': (100, 41, 20), 'max': (100, 100, 100), 'down': (0, 100, 0)}
for path in [render, *sources]:
    print(hashlib.sha256(path.read_bytes()).hexdigest(), path.name)
if verify:
    raw = read_output(work / 'DI_B01-direct-max-64-100.wav') * 10**(18 / 20)
    model = np.where(np.abs(raw) <= .89, raw,
                     np.sign(raw) * (.89 + .11 * np.tanh((np.abs(raw) - .89) / .11)))
    print('pre-clip peak', db(np.max(np.abs(raw))), 'frames over -1 dBFS',
          np.count_nonzero(np.max(np.abs(raw), axis=1) > 10**(-1 / 20)))
    _, off = measure(sources[2], 'direct', 'max', 64, 100, 0)
    _, on = measure(sources[2], 'direct', 'max', 64, 100, 1)
    print('peaks off/on, residual vs soft clip (dBFS)',
          db(np.abs(off).max()), db(np.abs(on).max()), db(np.abs(off-model).max()))
    sys.exit(int(not (db(np.abs(on).max()) <= -.99 and db(np.abs(off-model).max()) <= -100)))

bad = 0
with (work / 'results.csv').open('w', newline='') as stream:
    writer = csv.writer(stream)
    writer.writerow('input chain oct block sub pdc base_db sub_db sum_db gain_db angle_deg modulus rho '
                    'base_peak peak margin time_s channel half_error_db'.split())
    for source in sources:
        for block in (64, 512):
            for chain in ('direct', 'hot'):
                for mode in modes:
                    if mode == 'down' and chain != 'direct':
                        continue
                    for row in series(source, chain, mode, block):
                        writer.writerow(row)
                        stream.flush()
                        bad += row[-1] is not None and row[-1] > -100
                    print(source.stem, block, chain, mode, flush=True)
sys.exit(int(bad != 0))
