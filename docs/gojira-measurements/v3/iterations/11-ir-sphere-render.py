#!/usr/bin/env python3
"""11-ir-sphere: the IR ball, turned by automation, in the whole plug-in: allocations, state, latency, NaN, no change while it is off.

python3 11-ir-sphere-render.py RENDER DI.wav IR1.wav .. IR6.wav   (RENDER: buzzrig_render)
"""
import array, hashlib, math, pathlib, subprocess, sys, tempfile, wave
from concurrent.futures import ThreadPoolExecutor

exe, di, *irs = (pathlib.Path(a).resolve() for a in sys.argv[1:9])
keep = tempfile.TemporaryDirectory()
tmp = pathlib.Path(keep.name)
with wave.open(str(di)) as r:
    par, frames = r.getparams(), r.readframes(6 * r.getframerate())
inputs = {}
for rate in (44100, 48000, 96000):  # another rate only relabels the samples
    inputs[rate] = tmp / f"in{rate}.wav"
    with wave.open(str(inputs[rate]), "wb") as w:
        w.setparams(par._replace(framerate=rate, nframes=0))
        w.writeframes(frames)
slots = [x for i, f in enumerate(irs) for x in ("--ir", f"{'ABCDEF'[i]}={f}")]
slots += [x for s in "CDEF" for x in ("--set", f"cab{s}On=1")]
turn = ["--automate", "irBallRotation=-180:180", "--automate", "irBallTilt=170:-170", "--automate", "irBallFocus=0:100"]


def run(name, rate, block, args):
    out = tmp / (hashlib.md5(repr((name, rate, block)).encode()).hexdigest() + ".wav")
    r = subprocess.run([exe, "--in", inputs[rate], "--out", out, "--block", str(block), "--quiet", "--alloc-check", "--state-check", "--print-latency", "--warmup-sec", "0.01" if block == 1 else "0.1", *map(str, slots + args)],
                       capture_output=True, text=True)
    raw = out.read_bytes()
    out.unlink()
    data = array.array("f", raw[(p := raw.index(b"data") + 8):p + (len(raw) - p) // 4 * 4])
    return r, hashlib.sha256(raw).hexdigest()[:12], max(map(abs, data)), all(map(math.isfinite, data))


jobs = [(rate, block) for rate in (44100, 48000, 96000) for block in (1, 64, 512, 4096)]


def case(job):
    off = run("off", *job, [])
    idle = run("idle", *job, turn)  # moved while it is off
    on = run("on", *job, ["--set", "irBallOn=1", *turn])
    return job, off, idle, on


bad = 0
with ThreadPoolExecutor(4) as pool:
    for job, off, idle, on in pool.map(case, jobs):
        got = [dict(l.split("\t") for l in x[0].stdout.splitlines() if l.count("\t") == 1) for x in (off, idle, on)]
        clean = all(g["alloc_check_probe_active"] == "1" and g["alloc_check_new_calls"] == g["state_check_param_mismatch"] == g["state_check_slot_mismatch"] == "0" for g in got)
        latency = {g.get("reported_latency_samples", g.get("latency_samples")) for g in got}
        ok = clean and len(latency) == 1 and None not in latency and off[1] == idle[1] != on[1] and on[3] and 0 < on[2] < 4
        bad += not ok
        print("PASS" if ok else "FAIL", *job, off[1], idle[1], on[1], f"peak {on[2]:.3f}", "latency", *latency)
print("FAIL" if bad else "PASS", len(jobs) - bad, "of", len(jobs))
sys.exit(bad != 0)
