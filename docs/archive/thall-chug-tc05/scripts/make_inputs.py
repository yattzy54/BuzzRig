#!/usr/bin/env python3
"""TC-05 stimuli: plucked-bass-like sustained notes (48 kHz mono 24-bit).
E2 source note (for Transpose) at -18/-30 dBFS peak; natural notes E2,C2,A1,F#1,E1 at same levels."""
import math, csv, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from wavio import write_mono24, SR

BASE = Path(__file__).resolve().parent.parent
NOTES = {"E2": 82.4069, "C2": 65.4064, "A1": 55.0, "F#1": 46.2493, "E1": 41.2034}
LEVELS = [-18, -30]
NOTE_S, SLOT_S = 2.0, 3.0
HARM = [1.0, 0.55, 0.35, 0.22, 0.14, 0.09, 0.06, 0.04]

def note(f0, peak_db):
    n = int(NOTE_S * SR)
    x = [0.0]*n
    for k, a in enumerate(HARM, 1):
        fk = f0 * k
        if fk > 0.45*SR: break
        # slightly faster decay for upper harmonics (pluck-like), sustained fundamental
        tau = 1.6 / (1 + 0.15*(k-1))
        ph = 0.37 * k
        w = 2*math.pi*fk/SR
        for i in range(n):
            x[i] += a * math.exp(-i/(SR*tau)) * math.sin(w*i + ph)
    atk = int(0.004*SR)
    rel = int(0.05*SR)
    for i in range(n):
        g = min(1.0, i/atk) * min(1.0, (n-i)/rel)
        x[i] *= g
    pk = max(abs(v) for v in x)
    s = 10**(peak_db/20) / pk
    return [v*s for v in x]

def slot(x):
    return x + [0.0]*(int(SLOT_S*SR) - len(x))

rows = []
# source E2 (for Transpose): 2 slots (-18, -30)
src = []
for lv in LEVELS:
    rows.append(("src_E2_%d" % -lv, len(src)/SR, NOTES["E2"], lv))
    src += slot(note(NOTES["E2"], lv))
write_mono24(BASE/"inputs"/"tc05_src_E2.wav", src)
nat = []
for nm, f in NOTES.items():
    for lv in LEVELS:
        rows.append(("nat_%s_%d" % (nm, -lv), len(nat)/SR, f, lv))
        nat += slot(note(f, lv))
write_mono24(BASE/"inputs"/"tc05_natural.wav", nat)
with open(BASE/"inputs"/"natural_slots.csv", "w", newline="") as fh:
    w = csv.writer(fh); w.writerow(["slot","start_s","f0_hz","peak_dbfs"])
    for r in rows: w.writerow(r)
print("ok", len(src)/SR, len(nat)/SR)
