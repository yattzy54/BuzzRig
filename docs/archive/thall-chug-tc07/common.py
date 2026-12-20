"""TC-07 helpers: input generation, rendering and lock-in measurement (numpy).

Run with `uv run --with numpy python <script>.py ...` from this folder.
"""
import subprocess as sp
import wave
from pathlib import Path

import numpy as np

SR = 48000
HERE = Path(__file__).resolve().parent
INPUTS = HERE / 'inputs'
WORK = HERE / 'work'

# Steady tones: low edge of the 20 Hz HPF, the bells and the detector bands.
FREQS = [20.0, 23.1, 25.96, 30.87, 36.71, 41.2, 46.25, 55.0, 59.0, 65.41,
         82.41, 115.0, 185.0, 360.0, 1750.0]
LEVELS = [-36.0, -18.0, -6.0]
TONE_S, PAUSE_S, LEAD_S = 2.0, 0.4, 0.25
STEPS = list(range(0, 101, 5))


def write_wav(path, x, sr=SR):
    x = np.asarray(x, dtype=np.float64)
    if x.ndim == 1:
        x = x[:, None]
    pcm = np.clip(np.round(x * 8388607.0), -8388608, 8388607).astype('<i4')
    b = pcm.view(np.uint8).reshape(-1, 4)[:, :3].tobytes()
    with wave.open(str(path), 'wb') as w:
        w.setnchannels(x.shape[1]); w.setsampwidth(3); w.setframerate(sr); w.writeframes(b)


def read_wav(path):
    d = Path(path).read_bytes()
    pos, fmt, data = 12, None, None
    while pos + 8 <= len(d):
        cid = d[pos:pos + 4]; sz = int.from_bytes(d[pos + 4:pos + 8], 'little')
        if cid == b'fmt ':
            fmt = np.frombuffer(d[pos + 8:pos + 24], dtype='<u2')
            af, ch = int(fmt[0]), int(fmt[1])
            sr = int.from_bytes(d[pos + 12:pos + 16], 'little'); bits = int(fmt[7])
        elif cid == b'data':
            data = d[pos + 8:pos + 8 + sz]
        pos += 8 + sz + (sz & 1)
    if af == 3 and bits == 32:
        x = np.frombuffer(data, dtype='<f4').astype(np.float64)
    elif bits == 24:
        u = np.frombuffer(data, dtype=np.uint8).reshape(-1, 3)
        v = (u[:, 0].astype(np.int32) | (u[:, 1].astype(np.int32) << 8) | (u[:, 2].astype(np.int32) << 16))
        v = np.where(v >= 1 << 23, v - (1 << 24), v)
        x = v / 8388608.0
    elif bits == 16:
        x = np.frombuffer(data, dtype='<i2') / 32768.0
    elif bits == 32:
        x = np.frombuffer(data, dtype='<i4') / 2147483648.0
    else:
        raise ValueError(bits)
    return sr, x.reshape(-1, ch).T


def tone_plan():
    """List of (freq, level, start, end) in samples for the steady-tone file."""
    plan, t = [], int(LEAD_S * SR)
    n, p = int(TONE_S * SR), int(PAUSE_S * SR)
    for lv in LEVELS:
        for f in FREQS:
            plan.append((f, lv, t, t + n)); t += n + p
    return plan, t


def make_tones(path):
    plan, total = tone_plan()
    x = np.zeros(total)
    ramp = int(0.005 * SR)
    for f, lv, a, b in plan:
        i = np.arange(b - a)
        y = 10 ** (lv / 20) * np.sin(2 * np.pi * f * i / SR)
        w = np.ones(b - a); w[:ramp] = np.sin(np.linspace(0, np.pi / 2, ramp)) ** 2
        w[-ramp:] = w[:ramp][::-1]
        x[a:b] = y * w
    write_wav(path, x)
    return plan


def render(renderer, inp, out, chug=None, extra=()):
    cmd = [str(renderer), '--all-off', '--in', str(inp), '--out', str(out), '--quiet']
    if chug is not None:
        cmd += ['--set', f'chug={chug}']
    cmd += list(extra)
    sp.run(cmd, check=True)
    return read_wav(out)[1]


def lockin(x, f, a, b):
    """Complex amplitude of f in x[a:b], Hann window (Hann-corrected)."""
    seg = x[a:b]
    n = len(seg)
    w = np.hanning(n)
    ph = np.exp(-2j * np.pi * f * np.arange(a, b) / SR)
    return 2 * np.sum(seg * w * ph) / np.sum(w)
