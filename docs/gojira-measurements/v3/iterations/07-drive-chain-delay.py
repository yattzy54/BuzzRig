#!/usr/bin/env python3
# DEPRECATED (24-legacy-remove, R96): historical script referencing removed driveLayout/driveSel parameters.
"""Delay of each DRIVE pedal, samples, from a weak impulse. Two readings: the peak of the impulse, and the phase slope 0.7..6 kHz
without the minimum-phase part (that takes the steep low-pass of the oversampler out too, about 0.65 samples).

python3 07-drive-chain-delay.py RENDER WORKDIR [old]    old = a build with driveLayout / driveSel
Printed: excess delay behind the reported latency; for the old build behind the impulse without pedals.
"""
import pathlib, subprocess, sys
import numpy as np
from scipy.io import wavfile

exe, tmp, old = sys.argv[1], pathlib.Path(sys.argv[2]), "old" in sys.argv
ON = {"GRIT Pre-EQ": ["grindOn=1", "grindMode=0"], "GRIT sat": ["grindOn=1", "grindMode=1", "grindSat=1"],
      "OD": ["odOn=1"], "DIRT": ["drtOn=1"], "FUZZ Vintage": ["fuzzOn=1", "fuzzMode=0"], "FUZZ Modern": ["fuzzOn=1", "fuzzMode=1"], "SAW": ["hm2On=1"]}
SEL = {"GRIT": 2, "OD": 0, "DIRT": 1, "FUZZ": 3, "SAW": 0}
CASES = {"off": []} | ON
if not old:
    CASES |= {"all five": ["grindOn=1", "grindMode=1", "grindSat=1", "odOn=1", "drtOn=1", "fuzzOn=1", "hm2On=1"]}
N, AT = 32768, 4096
LEVEL = 1e-3 if old else 1e-7  # five pedals in a row reach their knees early

def excess(h, sr):
    H = np.fft.fft(h, 8 * N)
    mag = np.log(np.maximum(np.abs(H), np.abs(H).max() * 1e-6))
    c = np.fft.ifft(mag).real
    w = np.zeros(len(c)); w[0] = w[len(c) // 2] = 1; w[1:len(c) // 2] = 2
    rest = np.unwrap(np.angle(H / np.exp(np.fft.fft(c * w)))[: len(c) // 2])
    f = np.arange(len(c) // 2) / len(c)
    band = (f * sr > 700) & (f * sr < 6000)
    return -np.polyfit(2 * np.pi * f[band], rest[band], 1)[0]

def peak(h):
    k = 16
    H = np.fft.rfft(h[:4096])
    return np.argmax(np.abs(np.fft.irfft(H, 4096 * k))) / k

for sr in (44100, 48000, 96000):
    x = np.zeros((N, 2), np.float32); x[AT] = LEVEL
    wavfile.write(tmp / "imp.wav", sr, x)
    base, line = np.zeros(2), []
    for name, sets in CASES.items():
        if old and name != "off":
            sets = sets + ["driveLayout=1", f"driveSel={SEL[name.split()[0]]}"]
        args = [a for s in ["preFxSecOn=1", *sets] for a in ("--set", s)]
        r = subprocess.run([exe, "--in", tmp / "imp.wav", "--out", tmp / "o.wav", "--all-off", *args, "--print-latency", "--quiet"], capture_output=True, text=True, check=True)
        y = wavfile.read(tmp / "o.wav")[1][:, 0].astype(float)
        lat = int(r.stdout.split()[1])
        h = y[AT:] - y[-1]
        d = np.array([peak(h), excess(h, sr)])
        if old:
            base = d if name == "off" else base
            d = d - base - (0 if name == "off" or name.split()[0] in ("FUZZ", "SAW") else 4)  # Studio delays its first three pedals by 4
        else:
            d -= lat
        line.append(f"{name} {d[0]:+.2f} / {d[1]:+.2f}")
        if name == "off": line[-1] += f" (reported {lat})"
    print(sr, "|", " | ".join(line))
