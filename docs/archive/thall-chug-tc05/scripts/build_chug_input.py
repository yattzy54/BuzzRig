#!/usr/bin/env python3
"""Render saved Transpose-only results (Live/HQ, chug=0) and build the combined Chug-only input."""
import csv, subprocess, sys, math
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from wavio import write_mono24, read_wav, SR

BASE = Path(__file__).resolve().parent.parent
REND = BASE.parents[2] / "build" / "buzzrig_render"
INTS = [0, -4, -7, -10, -12]
f_e2 = 82.4069
nat_sr, nat = read_wav(BASE/"inputs"/"tc05_natural.wav")
x = list(nat[0])
slots = []
with open(BASE/"inputs"/"natural_slots.csv") as fh:
    for r in csv.DictReader(fh):
        if r["slot"].startswith("nat_"):
            slots.append(dict(slot=r["slot"], start_s=float(r["start_s"]), f0=float(r["f0_hz"]), kind="natural", mode="-", st=0, level=int(r["peak_dbfs"])))
for mode, hq in (("live", 0), ("hq", 1)):
    for st in INTS:
        out = BASE/"tr"/f"tr_{mode}_{st:+d}.wav"
        cmd = [str(REND), "--in", str(BASE/"inputs"/"tc05_src_E2.wav"), "--out", str(out), "--all-off",
               "--set", f"transpose={st}", "--set", "chug=0", "--set", f"pitchHq={hq}",
               "--compensate-latency", "--tail-sec", "0.2", "--quiet"]
        subprocess.run(cmd, check=True)
        sr, ch = read_wav(out)
        y = ch[0][: int(6.0*SR)]
        y += [0.0] * (int(6.0*SR) - len(y))
        for j, lv in enumerate((-18, -30)):
            slots.append(dict(slot=f"trs_{mode}_{st:+d}_{-lv}", start_s=len(x)/SR + 3.0*j, f0=f_e2*2**(st/12), kind="saved_transpose", mode=mode, st=st, level=lv))
        x += y
write_mono24(BASE/"inputs"/"tc05_chug_in.wav", x)
with open(BASE/"inputs"/"chug_slots.csv", "w", newline="") as fh:
    w = csv.DictWriter(fh, fieldnames=["slot","start_s","f0","kind","mode","st","level"]); w.writeheader(); w.writerows(slots)
print(len(x)/SR, len(slots))
