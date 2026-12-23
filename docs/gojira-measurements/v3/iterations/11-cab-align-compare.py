#!/usr/bin/env python3
"""R23: old projects with their own Delay values of Cab A / B, bit-identical in two buzzrig_render builds?

python3 11-cab-align-compare.py BASE CANDIDATE DI.wav [WORKDIR]
Projects are saved by BASE (old 0.05 ms steps) and opened by both.
"""
import hashlib, pathlib, subprocess, sys, tempfile

base, cand, di = (pathlib.Path(a).resolve() for a in sys.argv[1:4])
keep = tempfile.TemporaryDirectory(dir=sys.argv[4] if len(sys.argv) > 4 else None)
tmp = pathlib.Path(keep.name)

def pcm(path):
    raw = path.read_bytes()
    return hashlib.sha256(raw[raw.index(b"data"):]).hexdigest()

bad, seen, total = 0, set(), 0
for n, (a, b) in enumerate([(0, 0.35), (0.15, 7.15), (3.35, 0.05), (12.7, 19.95), (0.45, 0.6), (1.1, 2.3)]):
    project, junk = tmp / f"{n}.xml", tmp / "x.wav"
    subprocess.run([base, "--set", f"cabADelay={a}", "--set", f"cabBDelay={b}", "--in", di, "--out", junk, "--quiet", "--fixture-out", project],
                   check=True, capture_output=True)
    for block in (64, 512):
        got = []
        for exe in (base, cand):
            subprocess.run([exe, "--in", di, "--block", str(block), "--fixture-in", project, "--out", junk, "--quiet"], check=True, capture_output=True)
            got.append(pcm(junk))
        total += 1
        bad += got[0] != got[1]
        seen.add(got[0])
        print("PASS" if got[0] == got[1] else "FAIL", f"A {a} B {b} ms, block {block}", got[0][:8], got[1][:8])
print(f"{total - bad} of {total} bit-identical, {len(seen)} different outputs")
sys.exit(bad != 0)
