#!/usr/bin/env python3
"""24-lead: riff, solo with BOOST, riff again. python3 24-lead-listen.py RENDER DI_DIR NAM_FILE OUT_DIR   (needs numpy, scipy)

The guitar is glued from two recordings: DI_B01 (riff, from 10 s) and DI_A04 from 10 s (single notes, 8 dB up: that take is quieter).
BOOST goes on with the solo and off with the riff behind it, written like automation of a host. Prints K-weighted loudness (BS.1770) and peaks.
"""
import pathlib, subprocess, sys, tempfile
import numpy as np
from scipy.io import wavfile
from scipy.signal import lfilter

render, di, nam, out = (pathlib.Path(a) for a in sys.argv[1:5])
SR, ON, OFF, END = 48000, 8.0, 18.0, 25.0

def read(path):
    sr, x = wavfile.read(path)
    assert sr == SR
    x = x / 2.0 ** 31 if x.dtype == np.int32 else x / 32768.0 if x.dtype == np.int16 else x.astype(float)
    return x if x.ndim == 2 else np.stack([x, x], 1)

def loud(x):  # LUFS without gating
    e = 0.0
    for c in x.T:
        y = lfilter([1.53512485958697, -2.69169618940638, 1.19839281085285], [1, -1.69065929318241, 0.73248077421585], c)
        y = lfilter([1.0, -2.0, 1.0], [1, -1.99004745483398, 0.99007225036621], y)
        e += np.mean(y ** 2)
    return -0.691 + 10 * np.log10(e + 1e-20)

riff, solo = read(di / "DI_B01.wav"), read(di / "DI_A04.wav")
riff = riff[int(10 * SR):]
parts = [riff[:int(ON * SR)], solo[int(10 * SR):int(20 * SR)] * 10 ** (8 / 20), riff[int(ON * SR):int((END - 10) * SR)]]
for p in parts:  # 5 ms at both ends of each piece: no click of the glue
    f = np.linspace(0, 1, 240)[:, None]
    p[:240] *= f
    p[-240:] *= f[::-1]
guitar = np.concatenate(parts).astype(np.float32)

rigs = {"1-LEAD": ["--set", "ampUseNam=0"], "2-NAM": ["--nam", f"2={nam}", "--set", "ampUseNam=1"]}
takes = {"a-no-boost": None, "b-boost-as-it-comes": (3.0, 1.5, 20), "c-boost-stronger": (6.0, 3.0, 40)}
with tempfile.TemporaryDirectory() as tmp:
    source = pathlib.Path(tmp) / "guitar.wav"
    wavfile.write(source, SR, guitar)
    for rig, args in rigs.items():
        for take, amounts in takes.items():
            made = pathlib.Path(tmp) / "x.wav"
            boost = [] if amounts is None else ["--automate-env", f"boostOn=0:0:1,{ON}:1:1,{OFF}:0:1"] + [
                a for i, v in zip(("boostLevel", "boostGain", "boostDelay"), amounts) for a in ("--set", f"{i}={v}")]
            subprocess.run([render, "--in", source, "--out", made, "--block", "128", "--tail-sec", "2", "--quiet", "--set", "ampChannel=2", *args, *boost],
                           check=True, capture_output=True)
            y = read(made)
            cut = lambda a, b: y[int(a * SR):int(b * SR)]
            peak = 20 * np.log10(np.abs(y).max())
            print(f"{rig}-{take}: riff {loud(cut(0, ON)):.1f}  solo {loud(cut(ON, OFF)):.1f}  riff {loud(cut(OFF + 1, END)):.1f} LUFS, peak {peak:.1f} dBFS")
            wavfile.write(out / f"{rig}-{take}.wav", SR, (np.clip(y, -1, 1 - 2 ** -23) * 2 ** 31).astype(np.int32))
