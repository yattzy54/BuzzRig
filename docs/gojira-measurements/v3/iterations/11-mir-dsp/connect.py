#!/usr/bin/env python3
"""11-mir-dsp in the plugin: old sessions against the base, six slots under --alloc-check and --state-check.

python3 connect.py BASE CANDIDATE DI.wav [WORKDIR]    (two buzzrig_render builds)
"""
import hashlib, pathlib, random, struct, subprocess, sys, tempfile, wave
from concurrent.futures import ThreadPoolExecutor

base, cand, di = (pathlib.Path(a).resolve() for a in sys.argv[1:4])
keep = tempfile.TemporaryDirectory(dir=sys.argv[4] if len(sys.argv) > 4 else None)
tmp = pathlib.Path(keep.name)


def write(path, rate, channels, data):
    with wave.open(str(path), "wb") as w:
        w.setnchannels(channels), w.setsampwidth(3), w.setframerate(rate)
        w.writeframes(data)
    return path


def impulse(i, seconds):  # decaying noise behind a click, stereo
    rnd, n, out = random.Random(i), int(48000 * seconds), bytearray()
    for k in range(n):
        for _ in range(2):
            v = (0.7 if k == 0 else 0.0) + 0.25 * rnd.uniform(-1, 1) * 10 ** (-3 * k / n)
            out += struct.pack("<i", int(v * 8388607))[:3]
    return write(tmp / f"ir{i}.wav", 48000, 2, bytes(out))


with wave.open(str(di)) as r:
    par, frames = r.getparams(), r.readframes(8 * r.getframerate())
inputs = {}
for rate in (44100, 48000, 96000):  # another rate only relabels the samples
    inputs[rate] = tmp / f"in{rate}.wav"
    with wave.open(str(inputs[rate]), "wb") as w:
        w.setparams(par._replace(framerate=rate, nframes=0))
        w.writeframes(frames)
irs = [impulse(i, 0.05 if i % 2 else 0.2) for i in range(6)]


def run(exe, rate, block, args, out):
    r = subprocess.run([exe, "--in", inputs[rate], "--block", str(block), "--quiet", "--warmup-sec", "0.01" if block == 1 else "0.1", *map(str, args), "--out", out], capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(f"{args}: {r.stderr[-500:]}")
    raw = out.read_bytes()
    out.unlink()
    return hashlib.sha256(raw[raw.index(b"data"):]).hexdigest()[:12], dict(l.split("\t") for l in r.stdout.splitlines() if l.count("\t") == 1)


ab = ["--ir", f"A={irs[0]}", "--ir", f"B={irs[1]}"]
old = [(f"program {n}", ["--program", n], 48000, 512) for n in range(18)]
old += [("new instance", [], r, b) for r in (44100, 48000, 96000) for b in (64, 512, 4096)]
old += [("own IR in A and B", ab, r, b) for r, b in ((44100, 512), (48000, 64), (48000, 512), (96000, 4096))]
old += [("own IR in B, A off", ["--ir", f"B={irs[2]}", "--set", "cabAOn=0"], 48000, 512), ("Cab off", ["--set", "cabSecOn=0"], 48000, 512)]


def compare(job):  # rendered at once, and as a project saved by the base
    i, (name, args, rate, block) = job
    project = tmp / f"p{i}.xml"
    a = run(base, rate, block, [*args, "--fixture-out", project], tmp / f"{i}a.wav")[0]
    b = run(cand, rate, block, args, tmp / f"{i}b.wav")[0]
    pa = run(base, rate, block, ["--fixture-in", project], tmp / f"{i}c.wav")[0]
    pb = run(cand, rate, block, ["--fixture-in", project], tmp / f"{i}d.wav")[0]
    return name, rate, block, a, b, pa, pb


six = [a for i, s in enumerate("ABCDEF") for a in ("--ir", f"{s}={irs[i]}")]
six += [a for i, s in enumerate("CDEF") for a in ("--set", f"cab{s}Pan={0.4 * i - 0.6}", "--set", f"cab{s}Delay={0.5 * i}")]
moves = ["--automate-env", "cabCOn=0:1:1,2:0:1,4:1:1", "--automate-env", "cabDMute=0:0:1,3:1:1,5:0:1", "--automate-env", "cabESolo=0:0:1,1:1:1,1.5:0:1",
         "--automate-env", "cabFDelay=0:0,8:10"]


def checks(job):
    i, (rate, block) = job
    h, got = run(cand, rate, block, [*six, *moves, "--alloc-check", "--state-check", "--sr-check"], tmp / f"six{i}.wav")
    return rate, block, h, got


bad = 0
with ThreadPoolExecutor(3) as pool:
    for name, rate, block, a, b, pa, pb in pool.map(compare, enumerate(old)):
        ok = a == b and pa == pb
        bad += not ok
        print("PASS" if ok else "FAIL", name, rate, block, a, b, "project", pa, pb, flush=True)
    for rate, block, h, got in pool.map(checks, enumerate((r, b) for r in (44100, 48000, 96000) for b in (1, 64, 512, 4096))):
        ok = got["alloc_check_probe_active"] == "1" and got["alloc_check_new_calls"] == "0" \
            and got["state_check_param_mismatch"] == got["state_check_slot_mismatch"] == "0"
        bad += not ok
        print("PASS" if ok else "FAIL", "six slots, On/Mute/Solo/Delay automated", rate, block, h, {k: v for k, v in got.items() if "alloc" in k or "mismatch" in k}, flush=True)
print("different:", bad)
sys.exit(bad != 0)
