#!/usr/bin/env python3
"""11-cab-distance: what the new Distance law does to renders at default settings.

usage: 11-cab-distance.py BASE_RENDER NEW_RENDER DI_DIR WORK_DIR
  computed cabinets (presets 0..3): base and new must be bit-identical at five distances;
  microphones (4..9): LUFS-I new minus base, default Distance, seven DI, CLEAN and RHYTHM, seconds 2..17.
Needs numpy, soundfile, pyloudnorm."""
import concurrent.futures as cf, pathlib, subprocess, sys
import numpy as np, soundfile as sf, pyloudnorm as pyln

base, new, di_dir, work = map(pathlib.Path, sys.argv[1:5])
work.mkdir(parents=True, exist_ok=True)
dis = ["A01", "A02", "A03", "A04", "A06", "B01", "B02"]
for d in dis:
    x, sr = sf.read(di_dir / f"DI_{d}.wav", start=0, always_2d=True)
    sf.write(work / f"in-{d}.wav", x[2 * sr:17 * sr], sr, subtype="FLOAT")

def render(exe, d, preset, channel, extra=(), tag=""):
    out = work / f"{exe.name}-{d}-{preset}-{channel}{tag}.wav"
    subprocess.run([str(exe), "--in", str(work / f"in-{d}.wav"), "--out", str(out), "--cab-preset", f"A={preset}",
                    "--set", "ampCabLink=0", "--set", "ampUseNam=0", "--set", f"ampChannel={channel}", "--set", "cabAOn=1",
                    "--set", "cabBOn=0", "--set", "cabAPan=0", "--block", "512", *extra], check=True, stdout=subprocess.DEVNULL)
    x, sr = sf.read(out)
    out.unlink()
    return x, sr

def lufs(exe, d, preset, channel):
    x, sr = render(exe, d, preset, channel)
    return pyln.Meter(sr).integrated_loudness(x)

def same(d, preset, dist):
    extra = ("--set", f"cabAMicDist={dist}")
    return np.array_equal(render(base, d, preset, 1, extra, f"-{dist}")[0], render(new, d, preset, 1, extra, f"-{dist}")[0])

with cf.ThreadPoolExecutor(5) as pool:
    exact = list(pool.map(lambda a: same(*a), [(d, p, x) for d in ("A01", "B02") for p in range(4) for x in (0, 0.15, 0.5, 0.75, 1)]))
    print(f"computed cabinets bit-identical: {sum(exact)} of {len(exact)}")
    for channel, name in ((0, "CLEAN"), (1, "RHYTHM")):
        for preset in range(4, 10):
            a = list(pool.map(lambda d: lufs(base, d, preset, channel), dis))
            b = list(pool.map(lambda d: lufs(new, d, preset, channel), dis))
            delta = np.subtract(b, a)
            print(f"{name:6} preset {preset}: LUFS new-base mean {delta.mean():+.2f}, {delta.min():+.2f} .. {delta.max():+.2f}")
for d in dis:
    (work / f"in-{d}.wav").unlink()
