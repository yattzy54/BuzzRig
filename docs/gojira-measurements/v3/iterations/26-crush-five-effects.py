#!/usr/bin/env python3
# DEPRECATED (24-legacy-remove, R96): historical script referencing removed driveLayout/driveSel parameters.
"""R42: the five effects of version hint 16 (Flanger, Air Mix, Chord Hold, Grain Cloud, Bitcrusher) in buzzrig_render.

python3 26-crush-five-effects.py BASE CANDIDATE DI.wav [WORKDIR]
O1: projects saved by BASE with the parts that 24-sections-compare.py does not know (Multivoicer, Synth, IR ball, SUB, Radio, Glitch,
    EQ at the end, HM-2), opened by both builds: bit-identical. Programs 9..17 too.
All five on: no allocation, state identical after save / load / save, finite output, latency as without them; 44.1/48/96 kHz x blocks 1/64/512/4096.
"""
import array, hashlib, itertools, math, pathlib, subprocess, sys, tempfile, wave
from concurrent.futures import ThreadPoolExecutor

base, cand, di = (pathlib.Path(a).resolve() for a in sys.argv[1:4])
keep = tempfile.TemporaryDirectory(dir=sys.argv[4] if len(sys.argv) > 4 else None)
tmp = pathlib.Path(keep.name)

def cut(seconds, rate):  # another rate only relabels the DI
    path = tmp / f"in{rate}-{seconds}.wav"
    with wave.open(str(di)) as r:
        p = r.getparams()
        data = r.readframes(int(seconds * p.framerate))
    with wave.open(str(path), "wb") as w:
        w.setparams(p._replace(framerate=rate, nframes=0))
        w.writeframes(data)
    return path

inputs = {(s, r): cut(s, r) for s in (12, 3) for r in (44100, 48000, 96000)}

def pcm(path):
    raw = path.read_bytes()
    return hashlib.sha256(raw[raw.index(b"data"):]).hexdigest()

def sets(items): return [a for s in items for a in (["--set", s] if "=" in s else s.split())]

voices = ["mv_bypass=0", "mv_mix=80"]
rigs = [("Multivoicer POST", voices), ("Multivoicer PRE, Studio Gate, SUB, Tremolo", voices + ["mv_position=0", "kgOn=1", "subLevel=70", "tremOn=1"]),
        ("Synth", ["synth_bypass=0", "synth_mix=60"]), ("IR ball", ["irBallOn=1", "irBallRotation=40", "irBallTilt=-25"]),
        ("Glitch, Radio, EQ at the end", ["glitch_bypass=0", "glitch_chaos=50", "radio_bypass=0", "eqPosition=1"]),
        ("HM-2, Studio, Phaser, Chorus", ["driveLayout=1", "hm2On=1", "phsrOn=1", "chrOn=1"]), ("SUB, regular gate, OCT", ["subLevel=80", "gateThresh=-45", "octOn=1"])]
rigs += [(f"program {n}", [f"--program {n}"]) for n in range(9, 18)]
old = [(n, s, b, r) for n, s in rigs for b, r in (((512, 48000), (64, 44100), (4096, 96000)) if "program" not in n else ((512, 48000),))]

def compare(job):
    i, (name, s, block, rate) = job
    project, x = tmp / f"{i}.xml", tmp / f"{i}x.wav"
    subprocess.run([base, *sets(s), "--in", inputs[3, rate], "--out", x, "--quiet", "--fixture-out", project], check=True, capture_output=True)
    got = []
    for k, exe in enumerate((base, cand)):
        out = tmp / f"{i}-{k}.wav"
        r = subprocess.run([exe, "--in", inputs[12, rate], "--block", str(block), "--bpm", "120", "--quiet", "--print-latency", "--fixture-in", project, "--out", out],
                           check=True, capture_output=True, text=True)
        got.append((pcm(out), r.stdout.split()[1]))
        out.unlink()
    x.unlink()
    return got[0] == got[1], f"O1 {name}, {rate} Hz, block {block}, {got[0][0][:8]} / {got[1][0][:8]}, latency {got[0][1]} / {got[1][1]}"

five = ["flanger_on=1", "airMix=60", "sfreeze_on=1", "cloud_on=1", "crush_on=1", "crush_bits=6"]
hold = ["--automate-env", "sfreeze_hold=0:0:1,1:1:1,2.2:0:1"]
moving = [a for k, (i, lo, hi) in enumerate((("flanger_on", 0, 1), ("airMix", 0, 100), ("cloud_on", 0, 1), ("crush_on", 0, 1), ("sfreeze_on", 0, 1), ("secModOn", 0, 1), ("secPitchOn", 0, 1)))
          for a in ("--automate-env", i + "=" + ",".join(f"{0.1 + 0.02 * k + 0.23 * n:.2f}:{(hi, lo)[n % 2]}:1" for n in range(12)))]
moving += ["--automate", "crush_bits=4:16", "--automate", "cloud_density=1:80", "--automate", "flanger_rate=0.05:5", "--automate", "sfreeze_level=0:100"]
def together(job):
    i, (rate, block, more) = job
    switched = more == ["switched"]
    more = [] if switched else more
    out = tmp / f"t{i}.wav"
    warm = ["--warmup-sec", "0.05"] if block == 1 else []  # the tool sleeps 3 ms in every warm-up block
    r = subprocess.run([cand, *sets(five + more), *hold, *(moving if switched else []), *warm, "--in", inputs[3, rate], "--block", str(block), "--bpm", "120", "--print-latency",
                        "--alloc-check", "--state-check", "--sr-check", "--out", out], capture_output=True, text=True)
    facts = dict(l.split("\t") for l in r.stdout.splitlines() if l.count("\t") == 1)
    plain = subprocess.run([cand, *sets(more), *warm, "--in", inputs[3, rate], "--block", str(block), "--quiet", "--print-latency", "--out", tmp / f"p{i}.wav"], check=True, capture_output=True, text=True)
    samples = array.array("f", (raw := out.read_bytes())[raw.index(b"data") + 8:][:4 * (3 * rate * 2)])
    finite = all(math.isfinite(v) for v in samples)
    latency = plain.stdout.split()[1]
    good = (r.returncode == 0 and finite and pcm(out) != pcm(tmp / f"p{i}.wav") and facts.get("alloc_check_probe_active") == "1" and facts.get("alloc_check_new_calls") == "0"
            and facts.get("state_check_param_mismatch") == "0" and facts.get("state_check_slot_mismatch") == "0" and facts.get("latency_samples") == latency)
    peak = max(map(abs, samples))
    (tmp / f"p{i}.wav").unlink(); out.unlink()
    return good, (f"FIVE {rate} Hz, block {block}, {'all switched and turned' if switched else ' '.join(more) or 'default rig'}: allocations {facts.get('alloc_check_new_calls')}, state mismatches {facts.get('state_check_param_mismatch')}, "
                  f"latency {latency} / {facts.get('latency_samples')}, finite {finite}, peak {peak:.3f}")

bad = total = 0
with ThreadPoolExecutor(5) as pool:
    jobs = list(itertools.product((44100, 48000, 96000), (1, 64, 512, 4096), ([], voices + ["mv_position=0", "kgOn=1", "subLevel=50", "tremOn=1", "radio_bypass=0", "glitch_bypass=0"], ["switched"])))
    for ok, text in itertools.chain(pool.map(compare, enumerate(old)), pool.map(together, enumerate(jobs))):
        total += 1
        bad += not ok
        print("PASS" if ok else "FAIL", text, flush=True)
print(f"{total - bad} of {total}")
sys.exit(bad != 0)
