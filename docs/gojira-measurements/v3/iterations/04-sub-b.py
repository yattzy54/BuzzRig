#!/usr/bin/env python3
"""Run from repo root: python 04-sub-b.py BASE_SMOKE CANDIDATE_SMOKE RUN_DIR.
Requires NumPy/SciPy. Existing renders in RUN_DIR are reused.
"""
import hashlib
from pathlib import Path
import subprocess
import sys

import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, sosfilt

base, candidate, run = map(Path, sys.argv[1:])
run.mkdir(parents=True, exist_ok=True)
archive = Path('docs/archive')
inputs = {
    'low': archive / 'thall-chug-tc05/inputs/tc05_chug_in.wav',
    'di': archive / 'v2/ab-verification/work/in/DI_A01.wav',
    's2': archive / 'v2/inputs/synthetic/S2_-18.wav',
}


def read(path):
    sr, x = wavfile.read(path)
    if np.issubdtype(x.dtype, np.integer):
        x = x.astype(np.float64) / (2 ** (x.dtype.itemsize * 8 - 1))
    return sr, x.astype(np.float64).reshape(len(x), -1)


def db(value):
    return 20 * np.log10(max(value, 1e-12))


def rms(x):
    return np.sqrt(np.mean(x * x))


def render(exe, src, dest, mix=None):
    if not dest.exists():
        cmd = [str(exe), '--chug-render', str(src), str(dest), '0.5', '85', '145', '0', '0', '512']
        if mix is not None:
            cmd.append(str(mix))
        subprocess.run(cmd, check=True)
    return read(dest)


for tag, source in inputs.items():
    print(tag, 'input_sha', hashlib.sha256(source.read_bytes()).hexdigest(), flush=True)
    sr, before = render(base, source, run / f'base-{tag}.wav')
    _, zero = render(candidate, source, run / f'post-{tag}-0.wav', 0)
    _, half = render(candidate, source, run / f'post-{tag}-0.5.wav', 0.5)
    _, full = render(candidate, source, run / f'post-{tag}-1.wav', 1)
    latency = round(sr * 0.0012)
    aligned = np.zeros_like(before)
    aligned[latency:] = before[:-latency]
    delta = np.max(np.abs(zero - aligned))
    voice = full - zero
    ratio = db(rms(half - zero) / rms(voice))
    main_error = np.max(np.abs((half - zero) - 0.5 * voice))
    print(f'  SR={sr} PDC={latency} zero-null={db(delta):.3f} dBFS half/full={ratio:.5f} dB half residual={db(main_error):.3f} dBFS')
    for tag2, x in [('base', before), ('0', zero), ('50', half), ('100', full)]:
        print(f'  {tag2}: RMS={db(rms(x)):.3f} peak={db(np.max(np.abs(x))):.3f} dBFS')
    assert delta <= 1e-5 and abs(ratio + 6.0206) < 0.01 and main_error <= 1e-5
    assert np.isfinite(full).all()
    if tag == 's2':
        ref_path = archive / 'v2/runs/2026-12-19-v2/raw/reference/oct_13_1.wav'
        _, ref = read(ref_path)
        print('  Gojira OCT -1 SHA', hashlib.sha256(ref_path.read_bytes()).hexdigest())
        # Same specified filter on the reference to compare the octave branch.
        filtered_ref = sosfilt(butter(2, 125, fs=sr, output='sos'), ref, axis=0)
        for i, hz in enumerate((41.2, 55, 61.74, 73.42, 82.41, 110, 147, 220, 440, 880, 1760, 3520)):
            window = slice(int(sr * (1.5 + 2*i)), int(sr * (2.5 + 2*i)))
            v, r = voice[window, 0], filtered_ref[window, 0]
            if len(v) != sr or len(r) != sr:
                continue
            def peak(x):
                return np.argmax(abs(np.fft.rfft(x * np.hanning(len(x))))) * sr / len(x)
            print(f'  {hz:g}Hz voice/ref peak={peak(v):.1f}/{peak(r):.1f}Hz RMS={db(rms(v)):.2f}/{db(rms(r)):.2f}dBFS')
