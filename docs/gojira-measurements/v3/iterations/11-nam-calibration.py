#!/usr/bin/env python3
"""11-nam-calibration: a NAM model in the BuzzRig chain against the same model played by the NAM core alone.

    11-nam-calibration.py BUILD_DIR DI.wav WORK_DIR [--laws | --causes] MODEL.nam ...

DI: 48 kHz. Without an option: levels x rates x blocks x modes. --causes: where the differences come from. --laws: Gain, NORM, EQ, Master, metadata, defaults, clipper, Cab route.
Needs numpy and scipy, buzzrig_render and buzzrig_nam_control in BUILD_DIR. Models are named by the start of their SHA-256.
"""
import concurrent.futures as cf
import csv
import hashlib
import json
import pathlib
import subprocess
import sys

import numpy as np
from scipy import fft, optimize, signal
from scipy.io import wavfile

LEVELS = {"quiet": -24.0, "nominal": -12.0, "strong": -1.0}  # peak of the DI, dBFS
RATES, BLOCKS = (48000, 44100, 96000), (64, 512)
LEAD, START, SECONDS = 0.5, 6.0, 8.0
NEUTRAL = {"ampSecOn": 1, "ampChannel": 0, "ampBright": 0, "ampOutput": 0, "ampNormNam": 1, "ampUseNam": 1, "cabDynamics": 0,
           **{k: 5 for k in ("ampGain", "ampBass", "ampMid", "ampTreble", "ampPresence", "ampDepth", "ampMaster")}}
OUT_DB = -12.0  # Output Gain of the plugin in every render, taken out again: keeps the output clipper (knee 0.89) out of it


def db(x):
    return 20 * np.log10(max(float(x), 1e-12))


def gain(x_db):
    return 10 ** (x_db / 20)


def rms(x):
    return float(np.sqrt(np.mean(np.square(x))))


def convert(x, src, dst):
    if src == dst:
        return x
    g = np.gcd(src, dst)
    up, down = dst // g, src // g
    m = max(up, down)
    taps = signal.firwin(2 * 96 * m + 1, 0.965 / m, window=("kaiser", 14.0))
    return signal.resample_poly(x, up, down, window=taps)


def rbj(kind, sr, f, q, g_db=0.0):
    """RBJ cookbook biquads, written from the cookbook and not from the plugin."""
    a, w = 10 ** (g_db / 40), 2 * np.pi * f / sr
    c, al = np.cos(w), np.sin(w) / (2 * q)
    r = 2 * np.sqrt(a) * al
    if kind == "hp":
        b, d = [(1 + c) / 2, -(1 + c), (1 + c) / 2], [1 + al, -2 * c, 1 - al]
    elif kind == "lp":
        b, d = [(1 - c) / 2, 1 - c, (1 - c) / 2], [1 + al, -2 * c, 1 - al]
    elif kind == "peak":
        b, d = [1 + al * a, -2 * c, 1 - al * a], [1 + al / a, -2 * c, 1 - al / a]
    elif kind == "low":
        b = [a * ((a + 1) - (a - 1) * c + r), 2 * a * ((a - 1) - (a + 1) * c), a * ((a + 1) - (a - 1) * c - r)]
        d = [(a + 1) + (a - 1) * c + r, -2 * ((a - 1) + (a + 1) * c), (a + 1) + (a - 1) * c - r]
    else:
        b = [a * ((a + 1) + (a - 1) * c + r), -2 * a * ((a - 1) + (a + 1) * c), a * ((a + 1) + (a - 1) * c - r)]
        d = [(a + 1) - (a - 1) * c + r, 2 * ((a - 1) - (a + 1) * c), (a + 1) - (a - 1) * c - r]
    return np.array(b) / d[0], np.array(d) / d[0]


def run_filter(x, *spec):
    return signal.lfilter(*rbj(*spec), x)


def delayed(x, d):
    n = fft.next_fast_len(len(x) + 4096)
    f = np.fft.rfftfreq(n)
    return np.fft.irfft(np.fft.rfft(x, n) * np.exp(-2j * np.pi * f * d), n)[: len(x)]


def cut(x, sr):  # without the lead-in, the start of the models and the end of the filters
    return x[int((LEAD + 0.3) * sr): len(x) - int(0.2 * sr)]


def find_delay(y, ref, sr):
    a, b = cut(y, sr), cut(ref, sr)
    n = fft.next_fast_len(2 * len(a))
    cc = np.fft.irfft(np.fft.rfft(a, n) * np.conj(np.fft.rfft(b, n)), n)
    lag = np.arange(-300, 601)
    k = int(lag[np.argmax(cc[lag])])
    r = optimize.minimize_scalar(lambda d: residual(y, delayed(ref, d), sr), bounds=(k - 1.5, k + 1.5), method="bounded",
                                 options={"xatol": 1e-4})
    return float(r.x)


def residual(y, ref, sr):
    a, b = cut(y, sr), cut(ref, sr)
    return db(rms(a - b) / rms(b))


def thirds(y, ref, sr):
    a, b = cut(y, sr), cut(ref, sr)
    f = np.fft.rfftfreq(len(a), 1 / sr)
    w = np.hanning(len(a))
    pa, pb = (np.abs(np.fft.rfft(v * w)) ** 2 for v in (a, b))
    out = []
    for c in 1000 * 2.0 ** (np.arange(-12, 14) / 3):  # 63 Hz .. 20 kHz
        if c * 2 ** (1 / 6) >= sr / 2:
            break
        s = (f >= c * 2 ** (-1 / 6)) & (f < c * 2 ** (1 / 6))
        out.append((c, 10 * np.log10((pa[s].sum() + 1e-30) / (pb[s].sum() + 1e-30))))
    return out


class Bench:
    def __init__(self, build, di, work):
        self.build, self.work = pathlib.Path(build), pathlib.Path(work)
        self.work.mkdir(parents=True, exist_ok=True)
        sr, x = wavfile.read(di)
        assert sr == 48000
        x = np.asarray(x, dtype=np.float64)
        x = x[:, 0] if x.ndim > 1 else x
        x = x[int(START * sr): int((START + SECONDS) * sr)]
        x = x * np.minimum(1.0, np.arange(len(x)) / 480)
        x = np.concatenate([np.zeros(int(LEAD * sr)), x])
        self.di = {n: x / np.abs(x).max() * gain(l) for n, l in LEVELS.items()}
        self.count = 0

    def tmp(self, ext):
        self.count += 1
        return self.work / f"t{self.count}_{np.random.randint(1 << 30)}.{ext}"

    def render(self, x, sr, block, sets, model=None, gear="amp"):
        """The plugin. Returns left, right and the latency it reports."""
        i, o = self.tmp("wav"), self.tmp("wav")
        wavfile.write(i, sr, np.column_stack([x, x]).astype(np.float32))
        cmd = [self.build / "buzzrig_render", "--in", i, "--out", o, "--block", block, "--print-latency", "--quiet", "--all-off"]
        if model:
            cmd += ["--nam", f"0={model}", "--nam-gear", gear]
        for k, v in {"outputGain": OUT_DB, **sets}.items():
            cmd += ["--set", f"{k}={v}"]
        r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True)
        if r.returncode:
            raise RuntimeError(r.stderr[-400:])
        y = wavfile.read(o)[1].astype(np.float64) / gain({"outputGain": OUT_DB, **sets}["outputGain"])
        i.unlink(), o.unlink()
        latency = int(next(l.split("\t")[1] for l in r.stdout.splitlines() if l.startswith("latency_samples")))
        return y[: len(x), 0], y[: len(x), 1], latency

    def core(self, model, x, block):
        """The NAM core alone, at the 48 kHz of the models."""
        i, o = self.tmp("f32"), self.tmp("f32")
        x.astype(np.float32).tofile(i)
        r = subprocess.run([str(self.build / "buzzrig_nam_control"), str(model), "48000", str(block), str(i), str(o)],
                           capture_output=True, text=True, check=True)
        y = np.fromfile(o, dtype=np.float32).astype(np.float64)
        i.unlink(), o.unlink()
        return y, dict(l.split("\t") for l in r.stdout.splitlines())

    def control(self, model, x, sr, block, service, norm=True, pre_db=0.0):
        """x at the host rate -> the model at 48 kHz -> host rate. service: with the filters BuzzRig has around the model."""
        v = x * gain(pre_db)
        if service:
            v = run_filter(v, "hp", sr, 14.0, 0.707)
        y, info = self.core(model, convert(v, sr, 48000), block)
        if norm and info["loudness_db"] != "-":
            y = y * gain(-18.0 - float(info["loudness_db"]))
        y = convert(y, 48000, sr)
        y = np.pad(y, (0, max(0, len(x) - len(y))))[: len(x)]
        if service:
            y = run_filter(run_filter(y, "hp", sr, 18.0, 0.707), "lp", sr, 19500.0, 0.707)
        return y

    def cab_ir(self, sr):
        """Left and right impulse response of the Cab section with the Amp off, without the latency of the empty chain."""
        x = np.zeros(int(1.5 * sr))
        x[100] = 0.25
        l, r, lat = self.render(x, sr, 512, {"cabSecOn": 1, "cabDynamics": 0})
        empty = self.render(x, sr, 512, {})
        assert empty[2] == lat and np.argmax(np.abs(empty[0])) == 100 + lat and abs(empty[0][100 + lat] - 0.25) < 1e-6, "chain"
        rest = empty[0].copy()
        rest[100 + lat] = 0
        assert np.abs(rest).max() < 1e-7, "the empty chain is not a pure delay"
        return [v[100 + lat: 100 + lat + sr] / 0.25 for v in (l, r)], lat


def sha(p):
    return hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest()


def full(b, models, pool):
    irs = {sr: b.cab_ir(sr) for sr in RATES}
    jobs = [(m, lv, sr, mode) for m in models for lv in LEVELS for sr in RATES for mode in ("AMP", "AMP+CAB")]

    def one(job):
        m, lv, sr, mode = job
        x = convert(b.di[lv], 48000, sr)
        rows, outs = [], {}
        for block in BLOCKS:
            cab = mode == "AMP"
            y, right, latency = b.render(x, sr, block, {**NEUTRAL, "cabSecOn": int(cab)}, m, "amp" if cab else "amp-cab")
            outs[block] = y
            c1, c2 = (b.control(m, x, sr, block, s) for s in (False, True))
            if cab:
                c1, c2 = (signal.fftconvolve(c, irs[sr][0][0])[: len(c)] for c in (c1, c2))
            else:
                assert np.array_equal(y, right)
            d2 = find_delay(y, c2, sr)
            d1 = find_delay(y, c1, sr)
            a2 = delayed(c2, d2)
            t = thirds(y, delayed(c1, d2), sr)
            inside = [v for f, v in t if f < 10500]
            rows.append(dict(model=sha(m)[:8], mode=mode, level=lv, rate=sr, block=block,
                             rms_db=db(rms(cut(y, sr))), rms_diff=db(rms(cut(y, sr)) / rms(cut(c1, sr))),
                             peak_db=db(np.abs(cut(y, sr)).max()),
                             peak_diff=db(np.abs(cut(y, sr)).max() / np.abs(cut(c1, sr)).max()),
                             peak_diff_c2=db(np.abs(cut(y, sr)).max() / np.abs(cut(a2, sr)).max()),
                             reported=latency, delay=d2, delay_err=d2 - latency,
                             thirds_worst=max(inside, key=abs), t12k5=t[23][1], t16k=t[24][1],
                             res1=residual(y, delayed(c1, d1), sr), res2=residual(y, a2, sr)))
        same = residual(outs[64], outs[512], sr) if not np.array_equal(outs[64], outs[512]) else -240.0
        for r in rows:
            r["blocks"] = same
        return rows

    rows = [r for part in pool.map(one, jobs) for r in part]
    with open(b.work / "full.csv", "w", newline="") as f:
        w = csv.DictWriter(f, rows[0].keys(), lineterminator="\n")
        w.writeheader()
        w.writerows({k: f"{v:.3f}" if isinstance(v, float) else v for k, v in r.items()} for r in rows)
    print("rows", len(rows))
    keys = ("rms_diff", "peak_diff", "peak_diff_c2", "delay_err", "thirds_worst", "t12k5", "t16k")
    for mode in ("AMP", "AMP+CAB"):
        for sr in RATES:
            s = [r for r in rows if r["mode"] == mode and r["rate"] == sr]
            print(mode, sr, " ".join(f"{k}={max((r[k] for r in s), key=abs):+.2f}" for k in keys),
                  " ".join(f"{k}={min(r[k] for r in s):.1f}..{max(r[k] for r in s):.1f}" for k in ("res1", "res2", "blocks")),
                  "reported", sorted({r["reported"] for r in s}))


def laws(b, models, _pool):
    sr, block, off = 48000, 512, {**NEUTRAL, "cabSecOn": 0}
    x = b.di["nominal"]
    for m in models:
        print("== model", sha(m)[:8])
        base, _, lat = b.render(x, sr, block, off, m)
        level = lambda y, ref: f"level {db(rms(cut(y, sr)) / rms(cut(ref, sr))):+.2f} dB"
        for g in (0, 2.5, 6.2, 7.5, 10):
            y = b.render(x, sr, block, {**off, "ampGain": g}, m)[0]
            c = delayed(b.control(m, x, sr, block, True, pre_db=(g - 5) * 2.6), lat)
            print(f"gain {g}: input {(g - 5) * 2.6:+.2f} dB, residual {residual(y, c, sr):.1f} dB, {level(y, base)}")
        y = b.render(x * gain(6), sr, block, off, m)[0]
        print(f"DI +6 dB against inputGain +6 dB: residual {residual(b.render(x, sr, block, {**off, 'inputGain': 6}, m)[0], y, sr):.1f} dB")
        y = b.render(x, sr, block, {**off, "ampNormNam": 0}, m)[0]
        print(f"NORM off: residual {residual(y, delayed(b.control(m, x, sr, block, True, norm=False), lat), sr):.1f} dB, {level(y, base)}")
        for k, v, want in (("ampMaster", 0, -14), ("ampMaster", 10, 14), ("ampOutput", -20, -20), ("ampOutput", 12, 12)):
            y = b.render(x, sr, block, {**off, k: v, "outputGain": -24}, m)[0]
            print(f"{k} {v}: {level(y, base)}, residual against {want:+d} dB {residual(y, base * gain(want), sr):.1f} dB")
        for k, spec in {"ampBass": ("low", 140, 0.75, 1.3), "ampMid": ("peak", 620, 0.85, 1.1), "ampTreble": ("high", 2400, 0.75, 1.3),
                        "ampPresence": ("peak", 4100, 0.9, 1.3), "ampDepth": ("low", 92, 0.8, 1.2)}.items():
            for v in (0, 10):
                y = b.render(x, sr, block, {**off, k: v, "outputGain": -24}, m)[0]
                c = run_filter(base, spec[0], sr, spec[1], spec[2], (v - 5) * spec[3])
                print(f"{k} {v}: {spec[0]} {spec[1]} Hz {(v - 5) * spec[3]:+.1f} dB, residual {residual(y, c, sr):.1f} dB")
        # what the file says about levels
        j = json.loads(pathlib.Path(m).read_text())
        for what, meta in (("input/output_level_dbu changed", {"input_level_dbu": 25.0, "output_level_dbu": -5.0}),
                           ("loudness -50", {"loudness": -50.0})):
            p = b.tmp("nam")
            p.write_text(json.dumps({**j, "metadata": {**(j.get("metadata") or {}), **meta}}))
            y = b.render(x, sr, block, off, p)[0]
            p.unlink()
            print(f"{what}: {'bit-identical' if np.array_equal(y, base) else level(y, base)}")
        defaults = {"ampSecOn": 1, "ampChannel": 0, "cabSecOn": 0}
        y = b.render(x, sr, block, defaults, m)[0]
        t = [v for f, v in thirds(y, base, sr) if f < 10500]
        print(f"default knobs against neutral: {level(y, base)}, thirds {min(t):+.1f}..{max(t):+.1f} dB")
        for lv in LEVELS:  # the output clipper at Output Gain 0
            for norm in (1, 0):
                y0 = b.render(b.di[lv], sr, block, {**off, "ampNormNam": norm}, m)[0]
                y1 = b.render(b.di[lv], sr, block, {**off, "ampNormNam": norm, "outputGain": 0}, m)[0]
                print(f"clipper, {lv}, NORM {norm}: peak before {db(np.abs(y0).max()):+.1f} dBFS, above the knee "
                      f"{100 * np.mean(np.abs(y0) > 0.89):.2f} %, residual {residual(y1, y0, sr):.1f} dB")
        for gear in ("amp", "amp-cab"):  # the route of the Cab
            on = b.render(x, sr, block, {**off, "cabSecOn": 1}, m, gear)[0]
            of = b.render(x, sr, block, off, m, gear)[0]
            ir, _ = b.cab_ir(sr)
            print(f"gear {gear}: Cab off {'bit-identical to amp' if np.array_equal(of, base) else 'DIFFERS'}, Cab on against "
                  f"off through the impulse of the Cab {residual(on, signal.fftconvolve(base, ir[0])[: len(base)], sr):.1f} dB")


def lanczos(x, src, dst, a=12):
    """A conversion as a possible repair: 2a points of a Lanczos kernel, no delay."""
    pos = np.arange(int(len(x) * dst / src)) * (src / dst)
    k, v = np.floor(pos).astype(int), np.pad(x, a)
    y = np.zeros(len(pos))
    for j in range(1 - a, a + 1):
        t = pos - (k + j)
        y += v[np.clip(k + j + a, 0, len(v) - 1)] * np.sinc(t) * np.sinc(t / a)
    return y


def causes(b, models, _pool):
    sr, x = 48000, b.di["nominal"]
    for m in models:
        raw = b.core(m, x, 512)[0]
        c = cut(raw, sr)
        print(f"== model {sha(m)[:8]}: DC of the core {db(abs(c.mean())):.1f} dBFS, sound {db(c.std()):.1f} dBFS RMS")
        # the service filters one by one, 48 kHz, against the bare core
        pre = b.core(m, run_filter(x, "hp", sr, 14.0, 0.707), 512)[0]
        for name, y in (("14 Hz before", pre), ("18 Hz after", run_filter(raw, "hp", sr, 18.0, 0.707)),
                        ("5 Hz after (repair)", run_filter(raw, "hp", sr, 5.0, 0.707)),
                        ("19.5 kHz after", run_filter(raw, "lp", sr, 19500.0, 0.707))):
            t = max((v for f, v in thirds(y, raw, sr) if f < 10500), key=abs)
            print(f"filter {name}: residual {residual(delayed(y, -find_delay(y, raw, sr)), raw, sr):.1f} dB, worst third {t:+.2f} dB, "
                  f"peak {db(np.abs(cut(y, sr)).max() / np.abs(c).max()):+.2f} dB")
        # the rate conversion alone
        for host in (44100, 96000):
            h = convert(x, sr, host)
            ideal = b.control(m, h, host, 512, True)
            y = b.render(h, host, 512, {**NEUTRAL, "cabSecOn": 0}, m)[0]
            norm = b.core(m, x[:4800], 512)[1]["loudness_db"]
            z = b.core(m, lanczos(run_filter(h, "hp", host, 14.0, 0.707), host, sr), 512)[0]
            z = lanczos(z, sr, host)
            z = np.pad(z, (0, max(0, len(h) - len(z))))[: len(h)] * (1.0 if norm == "-" else gain(-18.0 - float(norm)))
            z = run_filter(run_filter(z, "hp", host, 18.0, 0.707), "lp", host, 19500.0, 0.707)
            for name, v in (("BuzzRig", delayed(y, -find_delay(y, ideal, host))), ("Lanczos 12 (repair)", z)):
                t = {round(f): g for f, g in thirds(v, ideal, host)}
                print(f"{host} {name}: residual {residual(v, ideal, host):.1f} dB, thirds " +
                      " ".join(f"{f}:{t[f]:+.2f}" for f in (8000, 10079, 12699, 16000)))
        # 30 kHz in a 96 kHz recording comes back at 18 kHz
        h = convert(x, sr, 96000)
        n = np.arange(len(h))
        tone = gain(-40) * np.sin(2 * np.pi * 30000 / 96000 * n)
        y = b.render(tone, 96000, 512, {**NEUTRAL, "cabSecOn": 0}, m)[0]
        t18 = b.render(gain(-40) * np.sin(2 * np.pi * 18000 / 96000 * n), 96000, 512, {**NEUTRAL, "cabSecOn": 0}, m)[0]
        at18 = lambda v: np.abs(np.mean(cut(v, 96000) * np.exp(-2j * np.pi * 18000 / 96000 * np.arange(len(cut(v, 96000))))))
        print(f"96000: a 30 kHz tone is heard at 18 kHz {db(at18(y) / at18(t18)):+.1f} dB from an 18 kHz tone of the same level")
        j = json.loads(pathlib.Path(m).read_text())
        if j["architecture"] == "SlimmableContainer":
            parts = []
            for sub in (j["config"]["submodels"][0], j["config"]["submodels"][-1]):
                p = b.tmp("nam")
                p.write_text(json.dumps(sub["model"]))
                parts.append(b.core(p, x, 512)[0])
                p.unlink()
            t = [v for f, v in thirds(parts[0], parts[1], sr) if f < 10500]
            print(f"container: default is the {'large' if np.array_equal(parts[1], raw) else 'OTHER'} model; small against large: "
                  f"residual {residual(parts[0], parts[1], sr):.1f} dB, thirds {min(t):+.1f}..{max(t):+.1f} dB")


def main():
    a = [v for v in sys.argv[1:] if not v.startswith("--")]
    if len(a) < 4:
        sys.exit(__doc__)
    b = Bench(*a[:3])
    print("DI", sha(a[1])[:16], "models", *(sha(m)[:16] for m in a[3:]))
    with cf.ThreadPoolExecutor(5) as pool:
        (laws if "--laws" in sys.argv else causes if "--causes" in sys.argv else full)(b, a[3:], pool)


if __name__ == "__main__":
    main()
