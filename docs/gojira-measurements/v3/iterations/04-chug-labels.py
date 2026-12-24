"""Audit the 00d hf sampling rule against visual marks on the same left-channel DIs."""
import argparse
import csv
import hashlib
from collections import Counter
from pathlib import Path
import runpy

import numpy as np

HERE = Path(__file__).resolve().parent
DI = HERE.parents[2] / "archive/v2/ab-verification/work/in"
TAIL = runpy.run_path(str(HERE / "00d-tc09-tail.py"))
MS = TAIL["SR"] // 1000
TOL = 15 * MS


def interval(ms):
    if 75 <= ms <= 100:
        return "75-100"
    return "other<120" if ms < 120 else ">=120"


def historical_hf(x):
    # 00d-chug-research.py: band(1000, 5000) and Series, default LAB=5 ms.
    size = 1 << (len(x) + 8192 - 1).bit_length()
    f = np.fft.rfftfreq(size, 1 / TAIL["SR"])
    m = 1 / np.sqrt(1 + (1000 / np.maximum(f, 1e-3)) ** 8) / np.sqrt(1 + (f / 5000) ** 8)
    hf = np.fft.irfft(np.fft.rfft(x, size) * m, size)[:len(x)]
    for _, start, end in TAIL["onsets"](x):
        if len(x) - start <= 8 * 240:
            continue
        label = "mid"
        if end - start >= 120 * MS:
            levels = [10 * np.log10(np.mean(hf[p:p + 960] ** 2) + 1e-20)
                      for p in range(start, start + 120 * MS, 240)]
            i = int(np.argmax(levels[:6]))
            fall = levels[i] - levels[i + 16]
            label = "mute" if fall >= 12 else "open" if fall <= 6 else "mid"
        yield start, end, label


def score(marks, events):
    # Disjoint ±15 ms onset windows. Count extra detections even within a true hit.
    if any(b[0] - a[0] <= 2 * TOL or b[0] < a[1] for a, b in zip(marks, marks[1:])):
        raise ValueError("Overlapping marks or ambiguous matching windows")
    candidates = {p: tag for p, _, tag in events
                  if any(a - TOL <= p < b for a, b, _, _ in marks)}
    counts = Counter()
    for i, (start, end, label, kind) in enumerate(marks):
        if kind == "next" and (i + 1 == len(marks) or marks[i + 1][0] != end):
            raise ValueError("Missing next onset")
        group = interval((end - start) // MS) if kind == "next" else "cut"
        counts[group, label] += 1
        if label == "other":
            continue
        match = [p for p in candidates if abs(start - p) <= TOL]
        if label == "uncertain":
            for p in match:
                del candidates[p]
        elif not match:
            counts[group, "miss"] += 1
        else:
            tag = candidates.pop(min(match, key=lambda p: abs(start - p)))
            counts[group, tag if tag == "mid" else "same" if tag == label else "wrong"] += 1
    return counts, len(candidates)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--di", type=Path, default=DI)
    parser.add_argument("--hf", type=Path, help="write separate historical events to a new CSV")
    args = parser.parse_args()
    for gap, expected in [(75, "75-100"), (100, "75-100"), (119, "other<120"),
                          (120, ">=120"), (121, ">=120")]:
        marks = [(0, gap * MS, "mute", "next"), (gap * MS, 500 * MS, "open", "cut")]
        counts, extra = score(marks, [(a, b, c) for a, b, c, _ in marks])
        assert counts[expected, "mute"] == counts[expected, "same"] == 1 and not extra
    with Path(__file__).with_suffix(".csv").open(encoding="utf-8") as f:
        rows = list(csv.DictReader(f))
    historical = []
    total = Counter()
    groups = ["75-100", "other<120", ">=120", "cut"]
    fields = ["mute", "open", "other", "uncertain", "miss", "mid", "wrong", "same"]
    print("DI RMS peak hf(mute/open/mid) extra", *groups, " | ", "/".join(fields))
    for name in TAIL["DI_NAMES"]:
        path = args.di / f"DI_{name}.wav"
        subset = [r for r in rows if r["di"] == name]
        if {r["sha256"] for r in subset} != {hashlib.sha256(path.read_bytes()).hexdigest()}:
            raise ValueError(f"{name}: missing labels or different DI")
        x = TAIL["read_wav"](path)
        marks = [(int(r["start_ms"]) * MS, int(r["end_ms"]) * MS, r["label"], r["end_kind"])
                 for r in subset]
        if any(not 0 <= a < b <= len(x) or tag not in fields[:4] or kind not in ("next", "cut")
               for a, b, tag, kind in marks):
            raise ValueError(f"{name}: invalid marks")
        events = list(historical_hf(x))
        historical.extend((name, *e) for e in events)
        old = Counter(tag for _, _, tag in events)
        counts, extra = score(marks, events)
        total.update(counts)
        print(name, f"{10*np.log10(np.mean(x*x)):.2f}", f"{20*np.log10(np.max(abs(x))):.2f}",
              "/".join(str(old[k]) for k in ("mute", "open", "mid")), extra,
              *("/".join(str(counts[g, k]) for k in fields) for g in groups))
    print("sum", *("/".join(str(total[g, k]) for k in fields) for g in groups))
    if args.hf:
        with args.hf.open("x", newline="") as f:
            writer = csv.writer(f)
            writer.writerow(["di", "start_sample", "end_sample", "hf"])
            writer.writerows(historical)


if __name__ == "__main__":
    main()
