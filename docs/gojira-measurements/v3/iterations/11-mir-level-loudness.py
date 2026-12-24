#!/usr/bin/env python3
"""11-mir-level: how well an estimate made from the IR alone predicts the loudness of a cab slot on a guitar.

  11-mir-level-loudness.py --clean di1.wav ... --amp amp1.wav ... --irs ir1.wav ... [--check g.wav ...] [--table "db,db,..."]

48 kHz files, read only. Loudness: K weighting (BS.1770), first 20 s, no gate. Every IR is brought to the same energy, as JUCE does.
Without --table prints kWeightDb of dsp/CabLoudness.h: the mean spectrum of the guitars behind K, half clean, half amp (the IRs
play no part in it). Then for each guitar the loudness of the IRs against the first one, and by how much the largest and the
smallest error of an estimate differ (dB): `flat` is IrMulti::gainDb, energy 80 Hz .. 8 kHz; `table` is CabLoudness.
"""
import argparse
import warnings
import numpy as np
from scipy import signal
from scipy.io import wavfile

warnings.simplefilter("ignore")
FS, N = 48000, 1 << 16
F = np.fft.rfftfreq(N, 1 / FS)
BANDS = 50 * 2 ** (np.arange(24) / 3)


def read(path, seconds=None):
    fs, x = wavfile.read(path)
    assert fs == FS, path
    x = x.astype(np.float64) / (1.0 if x.dtype.kind == "f" else np.iinfo(x.dtype).max)
    x = x.reshape(len(x), -1)
    return x[: int(seconds * fs)] if seconds else x


def k_power():
    out = 1.0
    for b, a in (([1.53512485958697, -2.69169618940638, 1.19839281085285], [1, -1.69065929318241, 0.73248077421585]),
                 ([1.0, -2.0, 1.0], [1, -1.99004745483398, 0.99007225036621])):
        out = out * np.abs(signal.freqz(b, a, worN=F, fs=FS)[1]) ** 2
    return out


K = k_power()


def guitar(path):  # power density behind K
    x = read(path, 20).mean(1)
    _, s = signal.welch(x, FS, nperseg=16384)
    s = np.interp(F, np.linspace(0, FS / 2, len(s)), s) * K
    return s / s.sum()


def bands(density):  # mean density of a third of an octave around each band
    return np.array([10 * np.log10(density[(F >= f * 2 ** (-1 / 6)) & (F < f * 2 ** (1 / 6))].mean()) for f in BANDS])


def from_table(db):
    at = 3 * np.log2(np.maximum(F, 1) / BANDS[0])
    return np.where((at >= 0) & (at <= 23), 10 ** (0.1 * np.interp(at, np.arange(24), db)), 0)


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    for name in ("clean", "amp", "irs", "check"):
        p.add_argument("--" + name, nargs="+", default=[])
    p.add_argument("--table")
    a = p.parse_args()
    if a.table:
        table = np.array([float(v) for v in a.table.split(",")])
    else:
        table = 0.5 * (np.mean([bands(guitar(g)) for g in a.clean], 0) + np.mean([bands(guitar(g)) for g in a.amp], 0))
        table = np.round(table - table.max(), 1)
        print("kWeightDb{" + ", ".join(f"{v:.1f}" for v in table) + "}")
    H = []
    for path in a.irs:
        h = read(path)[:N]
        h = h / np.sqrt((h ** 2).sum(0).max())
        H.append((np.abs(np.fft.rfft(h, N, axis=0)) ** 2).mean(1))
    H = np.array(H)
    loud = lambda w: 10 * np.log10((H * w).sum(1))
    band = np.abs(signal.freqz(*signal.butter(4, [80, 8000], "band", fs=FS), worN=F, fs=FS)[1]) ** 2
    est = {"flat": loud(band), "table": loud(from_table(table))}
    np.set_printoptions(precision=1, suppress=True, linewidth=150)
    print("table".ljust(16), est["table"] - est["table"][0])
    for path in a.clean + a.amp + a.check:
        m = loud(guitar(path))
        print(path.split("/")[-1][:15].ljust(16), m - m[0], "  ".join(f"{k} {np.ptp(m - e):.2f}" for k, e in est.items()))
