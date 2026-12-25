#!/usr/bin/env python3
"""11-cab-phase: what two built-in cabinets lose when they are summed.

    ./build/buzzrig_cab_mics_test --dump DIR
    python3 11-cab-phase.py DIR

Loss = power of (a + b) / 2 against the mean power of a and b, both brought to the same level first (a guitar-like
noise, 80 Hz-5 kHz), in the whole band (0 Hz to half the rate) and in the worst third of an octave from 80 Hz to 8 kHz.
Same measure as monoSums() of buzzrig_cab_mics_test. Tolerances, fixed before the first run (as in 11-cab-mics S1
and 11-cab-blends K3, K4): whole >= -0.5 dB, every third of an octave >= -2.5 dB.
"""
import sys
from itertools import combinations
from pathlib import Path

import numpy as np

RATES = (44100, 48000, 96000)
NAMES = ["Clean 2x12", "4x12 Modern", "4x12 Oversized", "BuzzOuter", "SM57", "e906", "MD421", "RE20", "U87", "RIBB"]
WHOLE, THIRD = -0.5, -2.5
# 24 points to the octave, 80 Hz to 8 kHz; third-octave windows move by a sixth.
F = 80.0 * 2.0 ** (np.arange(160) / 24.0)
WINDOWS = [slice(i, i + 8) for i in range(0, 153, 4)]
LINEAR = 4096  # behind F every response has this many points from 0 to half the rate, for the whole band


def grid(rate):
    return np.concatenate([F, (np.arange(LINEAR) + 0.5) * rate / 2 / LINEAR])

# The knobs of the factory mix: A = Oversized, B = Modern (every factory program but the one with own IRs).
KNOBS_A = dict(hpf=75.0, lpf=11500.0, pos=0.22, dist=0.15, level=0.0, pan=-0.18, delay=0.0)
KNOBS_B = dict(hpf=85.0, lpf=9800.0, pos=0.45, dist=0.25, level=-2.5, pan=0.18, delay=0.35)


def biquad(rate, kind, freq, q=0.707, gain=0.0):
    """The response at F of the filters of DualCabIR (same formulas)."""
    A = 10.0 ** (gain / 40.0)
    w0 = 2 * np.pi * min(max(freq, 15.0), rate * 0.45) / rate
    cw, al = np.cos(w0), np.sin(w0) / (2 * q)
    if kind == "hpf":
        b, a = [(1 + cw) / 2, -(1 + cw), (1 + cw) / 2], [1 + al, -2 * cw, 1 - al]
    elif kind == "lpf":
        b, a = [(1 - cw) / 2, 1 - cw, (1 - cw) / 2], [1 + al, -2 * cw, 1 - al]
    elif kind == "peak":
        b, a = [1 + al * A, -2 * cw, 1 - al * A], [1 + al / A, -2 * cw, 1 - al / A]
    else:
        s = 1 if kind == "low" else -1
        sa = 2 * np.sqrt(A) * al
        b = [A * ((A + 1) - s * (A - 1) * cw + sa), s * 2 * A * ((A - 1) - s * (A + 1) * cw),
             A * ((A + 1) - s * (A - 1) * cw - sa)]
        a = [(A + 1) + s * (A - 1) * cw + sa, -s * 2 * ((A - 1) + s * (A + 1) * cw), (A + 1) + s * (A - 1) * cw - sa]
    z = np.exp(-2j * np.pi * grid(rate) / rate)
    return (b[0] + b[1] * z + b[2] * z * z) / (a[0] + a[1] * z + a[2] * z * z)


def slot_filters(rate, k):
    """HPF, LPF and the microphone EQ of a slot."""
    axis = (0.25 - k["pos"]) * 18.0 - k["pos"] * 4.0 + k["dist"] * 3.5
    return (biquad(rate, "hpf", k["hpf"]) * biquad(rate, "lpf", k["lpf"]) * biquad(rate, "high", 2200.0, 0.70, axis)
            * biquad(rate, "peak", 3500.0, 1.4, -k["pos"] * 7.5) * biquad(rate, "low", 210.0, 0.70, (0.20 - k["dist"]) * 10.0))


def delay(rate, ms):
    """The delay line of DualCabIR: linear interpolation between two samples."""
    d = ms * 1e-3 * rate
    n = int(d)
    z = np.exp(-2j * np.pi * grid(rate) / rate)
    return z ** n * ((1 - (d - n)) + (d - n) * z)


def response(h, rate):
    return np.exp(-2j * np.pi * np.outer(grid(rate), np.arange(len(h))) / rate) @ h


def loss(a, b):
    """(whole, worst third, its centre in Hz) of the mono sum."""
    s = np.abs(a + b) ** 2 / 4
    m = (np.abs(a) ** 2 + np.abs(b) ** 2) / 2
    whole = 10 * np.log10(s[len(F):].sum() / m[len(F):].sum())
    thirds = [10 * np.log10(s[w].sum() / m[w].sum()) for w in WINDOWS]
    i = int(np.argmin(thirds))
    return whole, thirds[i], F[WINDOWS[i].start + 4]


def stereo_loss(a, b, pan):
    """A panned to -pan, B to +pan: (L + R) / 2 against the mean power of L and R."""
    lr = [(np.cos((p + 1) * np.pi / 4) * np.sqrt(2), np.sin((p + 1) * np.pi / 4) * np.sqrt(2)) for p in (-pan, pan)]
    return loss(a * lr[0][0] + b * lr[1][0], a * lr[0][1] + b * lr[1][1])


def align(x, y, rate):
    """IrAlign: integer lag of the strongest correlation peak and its sign; None where IrAlign changes nothing."""
    max_lag = int(np.ceil(0.010 * rate))
    length = min(max(len(x), len(y)), max(np.argmax(np.abs(x)), np.argmax(np.abs(y))) + int(0.05 * rate) + 1)
    a = np.zeros(length)
    a[:min(length, len(x))] = x[:length]
    b = np.zeros(length + 2 * (max_lag + 1))
    b[max_lag + 1:max_lag + 1 + min(length, len(y))] = y[:length]
    c = np.correlate(b, a, mode="valid")
    mag = np.abs(c)
    best = 1 + int(np.argmax(mag[1:-1]))
    peaks = [mag[m] for m in range(1, len(c) - 1) if abs(m - best) > 1 and mag[m] >= mag[m - 1] and mag[m] >= mag[m + 1]]
    corr = c[best] / np.sqrt(np.dot(a, a) * np.dot(b, b))
    if not (mag[best] >= mag[best - 1] and mag[best] >= mag[best + 1] and abs(corr) >= 0.35
            and (not peaks or mag[best] / max(peaks) >= 1.25)):
        return None
    return best - max_lag - 1, -1.0 if c[best] < 0 else 1.0


def equal_level(r):
    band = F <= 5000.0
    return r / np.sqrt(np.sum(np.abs(r[:len(F)][band]) ** 2 * 80.0 / F[band]))


def search(a, b, rate):
    """The Delay (0.01 ms, on one of the two) and the Phase of B with the least loss in the worst third of an octave."""
    found = None
    for sign in (1.0, -1.0):
        for step in range(-50, 51):
            ms = step / 100.0
            x = a * delay(rate, -ms) if ms < 0 else a
            y = b * delay(rate, ms) if ms > 0 else b
            w, t, hz = loss(x, sign * y)
            score = (min(w - WHOLE, 0) + min(t - THIRD, 0), t + w)
            if found is None or score > found[0]:
                found = (score, ms, sign, w, t, hz)
    return found[1:]


def fmt(v):
    return f"{v[0]:6.2f} {v[1]:7.2f} @{v[2]:5.0f}"


def who(ms, sign):
    side = "" if ms == 0 else f"{'B' if ms > 0 else 'A'} {abs(ms):.2f} ms"
    return (side or "0") + (" inv" if sign < 0 else "")


def main(folder):
    irs = {r: [np.fromfile(Path(folder) / f"{r}-{k}.f32", dtype="<f4").astype(float) for k in range(10)] for r in RATES}
    raw = {r: [response(h, r) for h in irs[r]] for r in RATES}
    pairs = list(combinations(range(10), 2))

    print("## All 45 pairs, equal level, equal knobs: Delay B 0 and 0.35 ms, before and after ALIGN (whole, worst third dB)")
    rows = {}
    for r in RATES:
        for a, b in pairs:
            x, y = equal_level(raw[r][a]), equal_level(raw[r][b])
            found = align(irs[r][a], irs[r][b], r)
            lag, sign = found if found else (0, 1.0)
            z = np.exp(-2j * np.pi * grid(r) / r)
            ax = x * z ** max(lag, 0)
            ay = sign * y * z ** max(-lag, 0)
            rows[r, a, b] = dict(zero=loss(x, y), factory=loss(x, y * delay(r, 0.35)), aligned=loss(ax, ay),
                                 pan=stereo_loss(x, y, 0.18), lag=lag, sign=sign, applied=found is not None,
                                 best=search(x, y, r))
    for r in RATES:
        v = [rows[r, a, b] for a, b in pairs]
        for key in ("zero", "factory", "aligned", "pan"):
            bad = sum(1 for q in v if q[key][0] < WHOLE or q[key][1] < THIRD)
            print(f"{r} {key:8s} pairs out of tolerance {bad:2d}/45, worst whole {min(q[key][0] for q in v):6.2f}, "
                  f"worst third {min(q[key][1] for q in v):7.2f}")
        bad = sum(1 for q in v if q["best"][2] < WHOLE or q["best"][3] < THIRD)
        print(f"{r} best     pairs out of tolerance {bad:2d}/45")

    print("\n## Pairs out of tolerance at Delay 0 on any rate (48 kHz row; setting = best Delay / Phase B at 48 kHz)")
    print("pair | delay 0 | ALIGN: setting, result | best: setting, result | best at 44.1 / 96")
    bad = [(a, b) for a, b in pairs
           if any(rows[r, a, b]["zero"][0] < WHOLE or rows[r, a, b]["zero"][1] < THIRD for r in RATES)]
    bad.sort(key=lambda p: rows[48000, p[0], p[1]]["zero"][1])
    for a, b in bad:
        q = rows[48000, a, b]
        ms, sign = q["best"][0], q["best"][1]
        other = []
        for r in (44100, 96000):
            x, y = equal_level(raw[r][a]), equal_level(raw[r][b])
            res = loss(x * delay(r, max(-ms, 0)), sign * y * delay(r, max(ms, 0)))
            other.append(f"{res[0]:.2f}/{res[1]:.2f}")
        align_text = who(q["lag"] / -48.0 if q["lag"] else 0.0, q["sign"]) if q["applied"] else "none"
        print(f"{NAMES[a]} + {NAMES[b]} | {fmt(q['zero'])} | {align_text}, {fmt(q['aligned'])} | "
              f"{who(ms, sign)}, {fmt(q['best'][2:])} | {', '.join(other)}")

    print("\n## The factory mix (A Oversized, B Modern, factory knobs): mono (L+R)/2 and pan 0")
    for r in RATES:
        a = raw[r][2] * slot_filters(r, KNOBS_A)
        b = raw[r][1] * slot_filters(r, KNOBS_B) * 10 ** (KNOBS_B["level"] / 20)
        for ms in (0.0, KNOBS_B["delay"]):
            y = b * delay(r, ms)
            print(f"{r} Delay B {ms:.2f}: pan 0 {fmt(loss(a, y))} | pan 0.18 {fmt(stereo_loss(a, y, 0.18))} | "
                  f"pan 0.5 {fmt(stereo_loss(a, y, 0.5))}")

    print("\n## The same from DualCabIR::process() (dumped by the test): left and right channel against the model")
    for r in RATES:
        for ms in (0, 35):
            both = np.fromfile(Path(folder) / f"{r}-mix{ms}.f32", dtype="<f4").astype(float).reshape(2, -1)
            y = raw[r][1] * slot_filters(r, KNOBS_B) * 10 ** (KNOBS_B["level"] / 20) * delay(r, ms / 100)
            x = raw[r][2] * slot_filters(r, KNOBS_A)
            for c, name in enumerate("LR"):
                gain = lambda k: (np.cos if c == 0 else np.sin)((k["pan"] + 1) * np.pi / 4) * np.sqrt(2)
                model = (x * gain(KNOBS_A) + y * gain(KNOBS_B)) / np.sqrt(2)
                err = 20 * np.log10(np.abs(response(both[c], r)) / np.abs(model))[:len(F)]
                print(f"{r} Delay B {ms / 100:.2f} {name}: largest difference 80 Hz-8 kHz {np.abs(err).max():.3f} dB")

    print("\n## The mixes proposed by 11-cab-blends (equal knobs of A, both at the same LEVEL)")
    mixes = [("SM57+e906", 4, 5, 0.0), ("SM57+RIBB", 4, 9, -0.02), ("MD421+U87", 6, 8, 0.0), ("e906+U87", 5, 8, 0.0)]
    for name, a, b, ms in mixes:
        for r in RATES:
            x, y = raw[r][a], raw[r][b]
            x, y = x * delay(r, max(-ms, 0)), y * delay(r, max(ms, 0))
            print(f"{name:10s} {r} {who(ms, 1):10s}: mono {fmt(loss(x, y))} | pan 0.18 {fmt(stereo_loss(x, y, 0.18))} | "
                  f"pan 0.5 {fmt(stereo_loss(x, y, 0.5))}")


if __name__ == "__main__":
    main(sys.argv[1])
