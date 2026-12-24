"""Offline R4a matrix. Run from repository root. See 04-chug-chain.md."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import csv
import hashlib
import itertools
import json
from pathlib import Path
import random
import re
import subprocess as sp
import tempfile
from collections import defaultdict

import numpy as np
from scipy import signal
from scipy.io import wavfile

SR = 48000
DI = Path("docs/archive/v2/ab-verification/work/in")
LABELS = Path(__file__).with_name("04-chug-labels.csv")
AMPS = {"chug": None, "buzz": 3, "lead": 2, "nam": 2}
MODES = ["bypass", "legacy0", "legacy50", "legacy75", "legacy100",
         "adv0", "adv50", "adv75", "adv100"]


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def read(path):
    sr, x = wavfile.read(path)
    if sr != SR or not np.isfinite(x).all():
        raise ValueError(f"Expected finite 48 kHz WAV: {path}")
    if x.dtype.kind == "i":
        x = x.astype(float) / (1 + np.iinfo(x.dtype).max)
    elif x.dtype.kind != "f":
        raise ValueError(x.dtype)
    return x.mean(axis=1, dtype=float) if x.ndim == 2 else x.astype(float)


def render(renderer, source, out, mode, shift, amp, comp, drive, nam):
    legacy = mode.startswith("legacy")
    p = dict(pitchSecOn=1, secPitchOn=1, pitchHq=0, transpose=shift,
             chug=int(mode[6:]) if legacy else 0, chugAdv_engine=int(not legacy),
             chugAdv_bypass=int(mode == "bypass"), chugAdv_low_cut=85,
             chugAdv_chug=int(mode[3:]) if mode.startswith("adv") else 0,
             chugAdv_out_trim=0, chugAdv_mode=0, chugAdv_focus_freq=145,
             chugAdv_sub_mix=0, secPreFxOn=1, compOn=int(comp),
             preFxSecOn=1, secDriveOn=1, odOn=int(drive), secModOn=0,
             ampSecOn=int(amp != "chug"), ampChannel=AMPS[amp] or 0,
             ampUseNam=int(amp == "nam"), ampCabLink=0, cabSecOn=int(amp != "chug"),
             cabAOn=1, cabAPan=0, cabBOn=0)
    args = [renderer, "--in", source, "--out", out, "--all-off", "--block", "512",
            "--warmup-sec", "0", "--compensate-latency", "--print-latency", "--cab-preset", "A=3", "--quiet"]
    if amp == "nam":
        args += ["--nam", f"2={nam}"]
    for k, v in p.items():
        args += ["--set", f"{k}={v}"]
    log = sp.check_output(args, text=True)
    latency = int(re.search(r"latency_samples\s+(\d+)", log)[1])
    return read(out), latency, p


def fundamental(x):
    """First strong periodic peak, at least three periods, otherwise unavailable."""
    if len(x) < 3*SR/350:
        return None
    y = signal.detrend(x[:5760])
    c = signal.correlate(y, y, method="fft")[len(y)-1:]
    peaks = signal.find_peaks(c, height=max(c[0] * .4, 1e-14))[0]
    peaks = peaks[(peaks >= SR / 350) & (peaks <= min(SR / 30, len(y) / 3))]
    if not len(peaks):
        return None
    f0 = SR / peaks[c[peaks] >= .9 * max(c[peaks])][0]
    w = np.hanning(len(y))
    spectrum = np.abs(np.fft.rfft(w*y, SR))
    if spectrum[round(f0)] < .1*max(spectrum):
        return None
    return f0


def db(x):
    return 10 * np.log10(max(1e-16, np.mean(x*x)))


def measure(x, events):
    # Causal filters avoid contamination by the next pick, including in the last millisecond.
    def band(lo, hi):
        return signal.sosfilt(signal.butter(2, (lo, hi), fs=SR, btype="bandpass", output="sos"), x)
    low, high = band(60, 250), band(1000, 5000)
    for start, end, f0 in events:
        y = x[start:min(end, start+5760)]
        result = dict(weight=db(low[start:start+len(y)]), attack=db(high[start:min(end, start+960)]),
                      residual=db(low[end-48:end]))
        if f0 and len(y)*f0 >= SR*3:
            w = np.hanning(len(y))
            a = abs(np.dot(w*y, np.exp((-2j*np.pi*f0/SR)*np.arange(len(y))))) / w.sum()
            result["fundamental"] = 20*np.log10(max(a*np.sqrt(2), 1e-8))
        if end-start >= SR//2:
            result["sustain"] = db(low[start+7200:start+24000])
        yield result


def loudness(x):
    proc = sp.run(["ffmpeg", "-hide_banner", "-f", "f32le", "-ar", str(SR), "-ac", "1",
                   "-i", "-", "-af", "loudnorm=print_format=json", "-f", "null", "-"],
                  input=x.astype("<f4").tobytes(), stderr=sp.PIPE, check=True)
    log = proc.stderr.decode()
    return float(json.loads(log[log.rfind("{"):log.rfind("}")+1])["input_i"])


def blind_pair(folder, ref, test, backing=None):
    folder.mkdir()
    xs = [ref, test]
    if backing is not None:
        xs = [x + backing for x in xs]
    levels = np.array([loudness(x) for x in xs])
    if not np.isfinite(levels).all():
        raise ValueError("No measurable loudness")
    ys = [x*10**((min(levels)-l)/20) for x, l in zip(xs, levels)]
    scale = max(1, max(np.max(abs(y)) for y in ys)/.89)
    ys = [(y/scale).astype("f4") for y in ys]
    diff = loudness(ys[1])-loudness(ys[0])
    if abs(diff) > .100001 or not np.isfinite(diff):
        raise ValueError(f"Loudness mismatch {diff} LU")
    flip = random.SystemRandom().randrange(2)
    for i, label in enumerate("AB"):
        wavfile.write(folder/f"{label}.wav", SR, ys[i ^ flip])
    return "AB"[flip], diff


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("renderer", type=Path)
    parser.add_argument("work", type=Path)
    parser.add_argument("--di", default="A06")
    parser.add_argument("--labels", type=Path, default=LABELS)
    parser.add_argument("--inputs", type=Path, default=DI)
    parser.add_argument("--nam", type=Path)
    parser.add_argument("--backing", type=Path, help="Aligned 48 kHz backing, same length as DI")
    parser.add_argument("--short", action="store_true", help="Full grid on the first second of labelled attacks")
    parser.add_argument("--jobs", type=int, default=1)
    parser.add_argument("--pairs", action="store_true", help="Matched BUZZ bypass vs Advanced 75")
    a = parser.parse_args()
    source = a.inputs/f"DI_{a.di}.wav"
    digest = sha(source)
    with a.labels.open() as f:
        rows = [r for r in csv.DictReader(f) if r["di"] == a.di and r["end_kind"] == "next" and r["label"] in ("mute", "open")]
    if not rows or any(r["sha256"] != digest for r in rows):
        raise ValueError("No usable labels or DI digest mismatch")
    x = read(source)
    backing = read(a.backing) if a.backing else None
    if backing is not None and len(backing) != len(x):
        raise ValueError("Backing length differs")
    rows.sort(key=lambda r: float(r["start_ms"]))
    def limits(r):
        return tuple(round(float(r[k])*48) for k in ("start_ms", "end_ms"))
    last = -1
    for r in rows:
        start, end = limits(r)
        if not (last <= start < end <= len(x) and end-start >= 48):
            raise ValueError(r)
        last = end
    if a.short:
        rows = [r for r in rows if limits(r)[1] <= limits(rows[0])[0]+SR]
        if not rows:
            raise ValueError("Pilot expects a first event under 1 s")
    a.work.mkdir(parents=True)
    meta = {"sha256": {str(p): sha(p) for p in (source, a.labels, a.renderer, a.nam, a.backing) if p},
            "sample_rate": SR, "block": 512, "cab": "A=3", "short": a.short,
            "omitted": [key for key, path in (("NAM", a.nam), ("mix", backing)) if path is None]}
    (a.work/"manifest.json").write_text(json.dumps(meta, indent=2))
    (a.work/"params.tsv").write_bytes(sp.check_output([a.renderer, "--print-params"]))
    amps = ["buzz", "lead"] + (["nam"] if a.nam else [])
    paths = [("chug", 0, 0), *itertools.product(amps, (0, 1), (0, 1))]
    shifts = (0, -2, -5, -12)
    groups = defaultdict(list)
    with tempfile.TemporaryDirectory() as td, (a.work/"events.csv").open("w") as data, \
            (a.work/"renders.jsonl").open("w") as renders:
        if a.short:
            source = Path(td)/"short.wav"
            x = x[:limits(rows[-1])[1]+2400]
            wavfile.write(source, SR, x.astype("f4"))
            if backing is not None:
                backing = backing[:len(x)]
        csvout = csv.writer(data)
        keys = ["di", "split", "instrument", "label", "interval", "shift", "stage", "comp", "od",
                "mode", "reference", "metric"]
        csvout.writerow(keys+["start_ms", "end_ms", "f0_hz", "dbfs", "delta_db"])
        for shift in shifts:
            for amp, comp, drive in paths:
                refs = {}
                def run(mode):
                    return render(a.renderer, source, Path(td)/(mode+".wav"), mode,
                                  shift, amp, comp, drive, a.nam)
                with ThreadPoolExecutor(max_workers=a.jobs) as pool:
                    results = list(pool.map(run, MODES))
                for mode, (y, latency, settings) in zip(MODES, results, strict=True):
                    if len(y) != len(x):
                        raise ValueError("Unexpected compensated length")
                    print(json.dumps(dict(stage=amp, mode=mode, latency=latency, params=settings,
                                          peak=float(np.max(abs(y))))), file=renders, flush=True)
                    if amp == "chug" and mode == "bypass":
                        events = [(s, e, fundamental(y[s:e])) for s, e in map(limits, rows)]
                    if mode == "bypass":
                        bypass = y
                    measures = list(measure(y, events))
                    if mode in ("bypass", "adv0"):
                        refs[mode] = measures
                    for ref, baseline in refs.items():
                        if ref == "adv0" and mode == "adv0":
                            continue
                        for r, (s, e, f0), values, base in zip(rows, events, measures, baseline, strict=True):
                            speed = "75-100" if 3600 <= e-s <= 4800 else "<120-other" if e-s < 5760 else ">=120"
                            for metric, val in values.items():
                                key = (a.di, r["split"], r["instrument"], r["label"], speed,
                                       shift, amp, comp, drive, mode, ref, metric)
                                delta = val-base[metric]
                                csvout.writerow((*key, r["start_ms"], r["end_ms"], f0, val, delta))
                                groups[key].append(delta)
                    if a.pairs and (shift, amp, comp, drive, mode) == (0, "buzz", 0, 0, "adv75"):
                        for context, bed in [("solo", None)] + ([("mix", backing)] if backing is not None else []):
                            key, diff = blind_pair(a.work/context, bypass, y, bed)
                            with (a.work/"key.txt").open("a") as f:
                                print(context, "bypass", key, "adv75 minus bypass LU", diff, file=f)
    if sha(a.renderer) != meta["sha256"][str(a.renderer)]:
        raise RuntimeError("Renderer changed during this run")
    with (a.work/"summary.csv").open("w") as f:
        out = csv.writer(f)
        out.writerow(keys+["n", "median_db", "median_abs_db", "p95_abs_db"])
        for key, values in groups.items():
            out.writerow((*key, len(values), np.median(values), np.median(np.abs(values)),
                          np.percentile(np.abs(values), 95)))


if __name__ == "__main__":
    main()
