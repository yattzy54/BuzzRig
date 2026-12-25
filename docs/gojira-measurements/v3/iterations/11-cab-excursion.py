"""11-cab-excursion: base against candidate through buzzrig_render.

python 11-cab-excursion.py <render-base> <render-new> <di-dir> <workdir>
"""
import subprocess, sys, pathlib
import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, sosfiltfilt

base, new, di, work = map(pathlib.Path, sys.argv[1:5])
RATE = 48000


def db(x):
    return 20 * np.log10(np.sqrt(np.mean(np.square(x))) + 1e-20)


def read(path):
    rate, x = wavfile.read(path)
    assert rate == RATE
    return x.astype(np.float64) / (np.iinfo(x.dtype).max if x.dtype.kind == "i" else 1.0)


def render(binary, src, amp, cab, amount, block=128):
    out = work / "out.wav"
    subprocess.run([str(binary), "--in", str(src), "--out", str(out), "--quiet", "--block", str(block),
                    "--set", "odOn=0", "--set", f"ampChannel={amp}", "--set", f"cabDynamics={amount}", *cab],
                   check=True, capture_output=True)
    return read(out)


own = work / "unit.wav"
wavfile.write(own, RATE, np.r_[0.5, np.zeros(255)].astype(np.float32))
CABS = {"default Hot+Rust": [], "open 2x12": ["--cab-preset", "A=0", "--set", "cabBOn=0"],
        "closed 4x12": ["--cab-preset", "A=1", "--set", "cabBOn=0"],
        "own IR": ["--ir", f"A={own}", "--set", "cabBOn=0"]}
low = butter(4, [40, 150], "bandpass", fs=RATE, output="sos")

print("| DI | amp | cab | 0 % equal (64, 512) | vs 0 %, dB base → new, 60 % | 100 % | peak 100 %, dBFS | "
      "at equal RMS: residual, dB | 40–150 Hz, dB |\n|---|---|---|---|---|---|---|---|---|")
for name in ("DI_A01", "DI_B02"):
    src = work / f"{name}.wav"
    rate, x = wavfile.read(di / f"{name}.wav")
    assert rate == RATE
    wavfile.write(src, rate, x[:10 * RATE])
    for amp in (1, 3):
        for label, cab in CABS.items():
            equal = [np.array_equal(render(base, src, amp, cab, 0, b), render(new, src, amp, cab, 0, b)) for b in (64, 512)]
            zero = render(new, src, amp, cab, 0)
            row = []
            for amount in (60, 100):
                a, b = render(base, src, amp, cab, amount), render(new, src, amp, cab, amount)
                row.append(f"{db(a) - db(zero):+.2f} → {db(b) - db(zero):+.2f}")
            matched = b * 10 ** ((db(a) - db(b)) / 20)
            print(f"| {name[3:]} | {amp} | {label} | {'да' if all(equal) else 'НЕТ'} | {row[0]} | {row[1]} | "
                  f"{20 * np.log10(np.abs(a).max()):.2f} → {20 * np.log10(np.abs(b).max()):.2f} | "
                  f"{'побитно' if np.array_equal(a, b) else f'{db(matched - a) - db(a):.1f}'} | "
                  f"{db(sosfiltfilt(low, matched, axis=0)) - db(sosfiltfilt(low, a, axis=0)):+.3f} |")
(work / "out.wav").unlink()
