#!/usr/bin/env python3
"""11-cab-load: base vs candidate renders. Usage: compare.py BASE_RENDER NEW_RENDER DI.wav WORKDIR (numpy, scipy)."""
import os, subprocess, sys
import numpy as np
from scipy.io import wavfile

base, new, di, work = sys.argv[1:5]
rate, x = wavfile.read(di)
src = os.path.join(work, "di10s.wav")
wavfile.write(src, rate, x[:10 * rate])

def render(exe, amp, dyn, extra=(), block=127):
    out = os.path.join(work, "out.wav")
    cmd = [exe, "--in", src, "--out", out, "--block", str(block), "--print-latency", "--set", "odOn=0",
           "--set", f"ampChannel={amp}", "--set", f"cabDynamics={dyn}", "--cab-preset", "A=2", "--cab-preset", "B=1", *extra]
    p = subprocess.run(cmd, capture_output=True, text=True, check=True)
    _, y = wavfile.read(out)
    os.remove(out)
    return y.astype(np.float64), p.stdout + p.stderr

db = lambda v: 20 * np.log10(v + 1e-30)
rms = lambda y: db(np.sqrt(np.mean(y ** 2)))

print("amp dyn | base dRMS / peak | new dRMS / peak")
for amp in range(4):
    zero = {e: render(e, amp, 0) for e in (base, new)}
    print(f"amp {amp} 0% identical base/new: {np.array_equal(zero[base][0], zero[new][0])}, latency lines: "
          f"{[l for l in zero[new][1].splitlines() if 'atency' in l or l.strip().isdigit()]}")
    for dyn in (30, 60, 100):
        row = []
        for e in (base, new):
            y = render(e, amp, dyn)[0]
            row.append(f"{rms(y) - rms(zero[e][0]):+.3f} / {db(np.abs(y).max()):.2f}")
        print(amp, dyn, "|", " | ".join(row), f"| 0% peak {db(np.abs(zero[new][0]).max()):.2f}")

print("Change of RMS by Dynamics 100 %, both cabs at the given Level (Rhythm)")
for level in (-12, 0, 6):
    knobs = ["--set", f"cabALevel={level}", "--set", f"cabBLevel={level}"]
    print(level, "dB:", " | ".join(f"{rms(render(e, 1, 100, knobs)[0]) - rms(render(e, 1, 0, knobs)[0]):+.3f}" for e in (base, new)))

long, short = render(new, 1, 100, block=512)[0], render(new, 1, 100, block=16)[0]
print("block 16 vs 512, max diff dBFS:", round(db(np.abs(long - short).max()), 1))
print(render(new, 2, 100, ["--alloc-check", "--state-check"])[1])
os.remove(src)
