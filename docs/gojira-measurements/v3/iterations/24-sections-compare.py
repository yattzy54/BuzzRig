#!/usr/bin/env python3
# DEPRECATED (24-legacy-remove, R96): historical script referencing removed driveLayout/driveSel parameters.
"""Old projects and old automation: is the output of two buzzrig_render builds bit-identical?

python3 24-sections-compare.py BASE CANDIDATE DI.wav [WORKDIR]
Projects are saved by BASE (--fixture-out) and opened by both, so the candidate meets a state without its new parameters.
"""
import hashlib, pathlib, subprocess, sys, tempfile, wave
from concurrent.futures import ThreadPoolExecutor

base, cand, di = (pathlib.Path(a).resolve() for a in sys.argv[1:4])
keep = tempfile.TemporaryDirectory(dir=sys.argv[4] if len(sys.argv) > 4 else None)
tmp = pathlib.Path(keep.name)

def cut(path, seconds, rate=None):  # the first seconds of the DI; another rate only relabels it (pitch moves, that is fine here)
    with wave.open(str(di)) as r:
        p = r.getparams()
        data = r.readframes(int(seconds * p.framerate))
    with wave.open(str(path), "wb") as w:
        w.setparams(p._replace(framerate=rate or p.framerate, nframes=0))
        w.writeframes(data)
    return path

inputs = {r: cut(tmp / f"in{r}.wav", 12, r) for r in (44100, 48000, 96000)}
pedals = [f"{p}=1" for p in ("compOn", "tgOn", "wowOn", "octOn", "grindOn", "odOn", "drtOn", "phsrOn", "chrOn")] + ["compThresh=-40", "wowPedal=70", "tgTrigger=1"]
square = lambda id_, *t: ["--automate-env", id_ + "=" + ",".join(f"{x}:{v}:1" for x, v in t)]
pitch = square("pitchSecOn", (0, 1), (1.3, 0), (2.9, 1), (5.03, 0), (5.2, 1), (9, 0))
drive = square("preFxSecOn", (0, 1), (2.1, 0), (3.7, 1), (6.01, 0), (6.1, 1), (10, 0))
cases = [("default", [], [], 512, 48000), ("default", [], [], 64, 48000), ("default", [], [], 512, 44100), ("default", [], [], 512, 96000)]
cases += [(f"program {n}", ["--program", str(n)], [], 512, 48000) for n in range(9)]
for b, r in ((512, 48000), (64, 48000), (512, 44100), (4096, 96000)):
    cases += [("all pedals", pedals, [], b, r), ("pitchSecOn off", pedals + ["pitchSecOn=0"], [], b, r), ("preFxSecOn off", pedals + ["preFxSecOn=0"], [], b, r),
              ("automation of both", pedals, pitch + drive, b, r)]
cases += [("Studio, automation of both", pedals + ["driveLayout=1", "driveSel=3", "fuzzOn=1"], pitch + drive, 512, 48000),
          ("HQ + Chug Advanced, automation", pedals + ["pitchHq=1", "chugAdv_engine=1", "chugAdv_chug=60"], pitch + drive, 512, 48000)]

def pcm(path):
    raw = path.read_bytes()
    return hashlib.sha256(raw[raw.index(b"data"):]).hexdigest()

def run(job):
    i, (name, sets, automation, block, rate) = job
    project = tmp / f"{i}.xml"
    args = [a for s in sets for a in (["--set", s] if "=" in s else [s])]
    io = ["--in", inputs[rate], "--block", str(block), "--bpm", "120", "--quiet", "--print-latency"]
    subprocess.run([base, *args, "--in", inputs[rate], "--out", tmp / f"{i}x.wav", "--quiet", "--fixture-out", project], check=True, capture_output=True)
    got = []
    for k, exe in enumerate((base, cand)):
        out = tmp / f"{i}-{k}.wav"
        r = subprocess.run([exe, *io, "--fixture-in", project, *automation, "--out", out], check=True, capture_output=True, text=True)
        got.append((pcm(out), r.stdout.split()[1]))
        out.unlink()
    (tmp / f"{i}x.wav").unlink()
    return name, block, rate, got

print("DI", hashlib.sha256(di.read_bytes()).hexdigest()[:8], "base", hashlib.sha256(base.read_bytes()).hexdigest()[:8],
      "candidate", hashlib.sha256(cand.read_bytes()).hexdigest()[:8])
bad, seen = 0, set()
with ThreadPoolExecutor(4) as pool:
    for name, block, rate, (a, b) in pool.map(run, enumerate(cases)):
        ok = a == b
        bad += not ok
        seen.add(a[0])
        print("PASS" if ok else "FAIL", f"{name}, {rate} Hz, block {block}, {a[0][:8]} / {b[0][:8]}, latency {a[1]} / {b[1]}")
print(f"{len(cases) - bad} of {len(cases)} bit-identical, {len(seen)} different outputs")
sys.exit(bad != 0)
