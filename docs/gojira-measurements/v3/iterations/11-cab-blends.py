#!/usr/bin/env python3
"""11-cab-blends: factory microphone pairs against the single microphones, offline through buzzrig_render.

  11-cab-blends.py fit    RENDER inputs.json WORK          LEVEL of each pair from the "fit" recordings
  11-cab-blends.py check  RENDER inputs.json WORK          K1..K9 on the "check" recordings, results in WORK/check.json
  11-cab-blends.py listen RENDER inputs.json WORK OUT      blind WAV files and OUT/key.csv (never printed)

inputs.json stays outside Git: {"fit": {name: [wav, start s]}, "check": {"rhythm"|"solo"|"bridge": [wav, start s]}}.
"""
import concurrent.futures as cf, csv, hashlib, itertools, json, pathlib, secrets, subprocess, sys
import numpy as np
from scipy.io import wavfile
from scipy.signal import bilinear_zpk, lfilter, resample_poly, correlate, zpk2tf

MICS = {"SM57": 4, "e906": 5, "MD421": 6, "RE20": 7, "U87": 8, "RIBB": 9}
AMPS = ["CLEAN", "RHYTHM", "LEAD", "BUZZ"]
SECONDS, JOBS = 15.0, 5
# name: A, B, main amps, LEVEL of both (from `fit`)
PAIRS = {"1": ("SM57", "e906", ["RHYTHM"]), "2": ("SM57", "RIBB", ["RHYTHM", "CLEAN"]), "3": ("MD421", "U87", ["LEAD"]),
         "R": ("e906", "U87", ["RHYTHM"])}  # R: proposed instead of pair 1
LEVELS = {"1": (-3.0, -3.0), "2": (-2.7, -2.7), "3": (-2.9, -2.9), "R": (-2.9, -2.9)}
DELAY_A = {"2": 0.02}  # ms: the ribbon comes later, so the SM57 waits
MAIN_DI = {"CLEAN": "bridge", "RHYTHM": "rhythm", "LEAD": "solo", "BUZZ": "rhythm"}
TONE = {"Hpf": 75, "Lpf": 11500, "MicPos": 0.22, "MicDist": 0.15}


# ---- signals ----
def read(path):
    sr, x = wavfile.read(path)
    x = x / 2.0 ** 31 if x.dtype == np.int32 else x / 32768.0 if x.dtype == np.int16 else x.astype(float)
    return sr, x if x.ndim == 2 else x[:, None]

def write24(path, sr, x):
    """PCM24 through ffmpeg: scipy has no 24-bit writer."""
    raw = (np.clip(x, -1, 1 - 2 ** -23) * 2 ** 31).astype("<i4").tobytes()
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "s32le", "-ar", str(sr), "-ac", str(x.shape[1]), "-i", "-",
                    "-c:a", "pcm_s24le", "-map_metadata", "-1", "-fflags", "+bitexact", "-flags:a", "+bitexact", path], input=raw, check=True)

def db(p): return 10 * np.log10(max(float(p), 1e-30))

def k_weight(x, sr):
    f0, g, q = 1681.974450955533, 3.999843853973347, 0.7071752369554196
    k = np.tan(np.pi * f0 / sr); vh = 10 ** (g / 20); vb = vh ** 0.4996667741545416; a0 = 1 + k / q + k * k
    y = lfilter([(vh + vb * k / q + k * k) / a0, 2 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0],
                [1, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0], x, axis=0)
    f0, q = 38.13547087602444, 0.5003270373238773
    k = np.tan(np.pi * f0 / sr); a0 = 1 + k / q + k * k
    return lfilter([1, -2, 1], [1, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0], y, axis=0)

def lufs(x, sr):
    """Integrated loudness, BS.1770-4."""
    e = np.vstack([np.zeros((1, x.shape[1])), np.cumsum(k_weight(x, sr) ** 2, axis=0)])
    n, hop = int(0.4 * sr), int(0.1 * sr)
    at = np.arange(0, len(x) - n + 1, hop)
    p = ((e[at + n] - e[at]) / n).sum(1)
    p = p[p > 10 ** ((-70 + 0.691) / 10)]
    p = p[p > p.mean() * 0.1]
    return -0.691 + db(p.mean())

def true_peak(x): return 20 * np.log10(np.abs(resample_poly(x, 4, 1, axis=0)).max())

THIRDS = [1000 * 2 ** (n / 3) for n in range(-11, 10)]  # 79 Hz .. 8 kHz

def power(x, sr, lo, hi):
    f = np.fft.rfftfreq(len(x), 1 / sr)
    s = np.abs(np.fft.rfft(x, axis=0)) ** 2
    m = (f >= lo) & (f < hi)
    return s[m].sum(0)

def loss(total, parts, sr):
    """(80 Hz..8 kHz, worst third, its centre). total and parts: functions of a band giving power."""
    whole = db(total(80, 8000)) - db(parts(80, 8000))
    t = [(db(total(f * 2 ** (-1 / 6), f * 2 ** (1 / 6))) - db(parts(f * 2 ** (-1 / 6), f * 2 ** (1 / 6))), f) for f in THIRDS]
    return whole, *min(t)


# ---- renders ----
class Bench:
    def __init__(self, render, inputs, work):
        self.render, self.inputs, self.work = render, json.loads(pathlib.Path(inputs).read_text()), pathlib.Path(work)
        self.work.mkdir(parents=True, exist_ok=True)

    def di(self, group, name, sr=48000):
        out = self.work / f"di-{name}-{sr}.wav"
        if not out.exists():
            path, start = self.inputs[group][name]
            raw = subprocess.run(["ffmpeg", "-v", "error", "-ss", str(start), "-t", str(SECONDS), "-i", path, "-map", "0:a:0", "-af", "pan=mono|c0=c0",
                                  "-f", "f64le", "-ar", "48000", "-"], check=True, capture_output=True).stdout
            x = np.frombuffer(raw)
            if sr != 48000: x = resample_poly(x, *{44100: (147, 160), 96000: (2, 1)}[sr])
            wavfile.write(out, sr, x.astype(np.float32))
        return out

    def run(self, name, src, sets, presets=(), extra=()):
        """Returns (sr, audio, stdout + stderr)."""
        out = self.work / f"{name}.wav"
        cmd = [self.render, "--in", src, "--out", out, "--block", "512"]
        if sets is not None:
            cmd += ["--all-off"]
            for k, v in {"cabSecOn": 1, "ampUseNam": 0, "cabDynamics": 0, **sets}.items(): cmd += ["--set", f"{k}={v}"]
        for slot, p in presets: cmd += ["--cab-preset", f"{slot}={p}"]
        r = subprocess.run([str(c) for c in (*cmd, *extra)], capture_output=True, text=True)
        if r.returncode: raise RuntimeError(r.stderr[-800:])
        sr, x = read(out)
        out.unlink()
        return sr, x, r.stdout + r.stderr

def slot(s, on, level=0.0, pan=0.0, delay=0.0, phase=0, tone=TONE):
    return {f"cab{s}On": int(on), f"cab{s}Level": level, f"cab{s}Pan": pan, f"cab{s}Delay": delay, f"cab{s}Phase": phase, **{f"cab{s}{k}": v for k, v in tone.items()}}

def single(mic): return {**slot("A", 1), **slot("B", 0)}, [("A", MICS[mic])]

def blend(p, levels=None, pan=0.0):
    a, b, _ = PAIRS[p]
    la, lb = levels or LEVELS[p]
    return {**slot("A", 1, la, -pan, DELAY_A.get(p, 0.0)), **slot("B", 1, lb, pan)}, [("A", MICS[a]), ("B", MICS[b])]

def amp(i): return {"ampSecOn": 1, "ampChannel": i}

def many(jobs):
    with cf.ThreadPoolExecutor(JOBS) as ex:
        return dict(zip(jobs, ex.map(lambda f: f(), jobs.values())))


def fit(b):
    names = list(b.inputs["fit"])
    for n in names: b.di("fit", n)
    jobs = {}
    for n, i in itertools.product(names, range(4)):
        for m in sorted({m for p in PAIRS.values() for m in p[:2]}):
            s, c = single(m)
            jobs[n, i, m] = lambda n=n, i=i, m=m, s=s, c=c: b.run(f"f-{n}-{i}-{m}", b.di("fit", n), {**s, **amp(i)}, c)[1]
    got = many(jobs)
    for p, (x, y, main) in PAIRS.items():
        gap, diff = [], []
        for i in range(4):
            la, lb, lm = ([lufs(f(n), 48000) for n in names] for f in (lambda n: got[n, i, x], lambda n: got[n, i, y], lambda n: (got[n, i, x] + got[n, i, y]) * 0.70710678))
            diff.append(np.mean(np.array(la) - lb))
            gap.append(np.mean(np.array(lm) - (np.array(la) + lb) / 2))
        mid = (max(gap) + min(gap)) / 2
        print(f"pair {p} {x}+{y}: A-B by amp {np.round(diff, 2)}, blend above the mean of singles {np.round(gap, 2)}, LEVEL of both {-mid:.2f}")


def check(b):
    res = {}
    # K3..K5: the cabinet alone, an impulse through the processor with the amp off
    for sr in (44100, 48000, 96000):
        x = np.zeros((sr, 1)); x[sr // 10] = 0.25
        src = b.work / f"imp-{sr}.wav"
        wavfile.write(src, sr, x[:, 0].astype(np.float32))
        for p, (ma, mb, _) in PAIRS.items():
            s, c = blend(p)
            off = {"ampSecOn": 0}
            solo = {k: b.run(f"i-{k}", src, {**s, **off, f"cab{'B' if k == 'A' else 'A'}On": 0}, c)[1][:, 0] * 0.70710678 for k in "AB"}
            both = b.run("i-both", src, {**s, **off}, c)[1]
            inv = b.run("i-inv", src, {**s, **off, "cabBPhase": 1}, c)[1][:, 0]
            A, B = solo["A"], solo["B"]
            r = {"superposition_dB": db(np.sum((both[:, 0] - A - B) ** 2) / np.sum(both[:, 0] ** 2)),
                 "K3": loss(lambda lo, hi: power(both[:, 0], sr, lo, hi), lambda lo, hi: (power(A, sr, lo, hi) ** .5 + power(B, sr, lo, hi) ** .5) ** 2, sr)}
            for pan in (0.18, 0.5):
                s2, _ = blend(p, pan=pan)
                w = b.run("i-pan", src, {**s2, **off}, c)[1]
                r[f"K4_pan{pan}"] = loss(lambda lo, hi: power(w.mean(1), sr, lo, hi), lambda lo, hi: power(w, sr, lo, hi).mean(), sr)
            curve = lambda v: (lambda c: c - c.mean())(np.array([db(power(v, sr, f * 2 ** (-1 / 6), f * 2 ** (1 / 6))) for f in THIRDS]))
            far = {m: curve(both[:, 0]) - curve(v) for m, v in ((ma, A), (mb, B))}  # the level is taken out
            r["blend_vs_single_rms_max_dB"] = {m: (float(np.sqrt(np.mean(v ** 2))), float(np.abs(v).max())) for m, v in far.items()}
            up = 16
            band = lambda v: np.fft.irfft(np.where((lambda f: (f >= 80) & (f <= 8000))(np.fft.rfftfreq(len(v), 1 / sr)), np.fft.rfft(v), 0), len(v))
            ua, ub = (resample_poly(band(v), up, 1) for v in (A, B))
            n = int(0.0005 * sr * up)
            cc = np.array([np.dot(ua[n:-n], np.roll(ub, -k)[n:-n]) for k in range(-n, n + 1)]) / np.sqrt(np.dot(ua, ua) * np.dot(ub, ub))
            k = int(np.argmax(np.abs(cc)))
            e0 = np.dot(ua, ua) + np.dot(ub, ub)
            nrm = np.sqrt(np.dot(ua, ua) * np.dot(ub, ub))
            r["K5"] = {"corr": cc[k], "B_late_ms": (k - n) / (sr * up) * 1e3, "gain_of_best_delay_dB": db((e0 + 2 * nrm * cc.max()) / (e0 + 2 * nrm * cc[n])),
                       "inverted_dB": db(power(inv, sr, 80, 8000)) - db(power(both[:, 0], sr, 80, 8000))}
            # what a microphone put into slot B gets while the factory values of B stay
            d, _ = blend(p)
            d.update(slot("B", 1, -2.5, 0.18, 0.35, tone={"Hpf": 85, "Lpf": 9800, "MicPos": 0.45, "MicDist": 0.25}), cabALevel=0, cabAPan=-0.18, cabADelay=0)
            w = b.run("i-def", src, {**d, **off}, c)[1]
            da, dB_ = (b.run("i-def1", src, {**d, **off, f"cab{o}On": 0}, c)[1].mean(1) * 0.70710678 for o in "BA")
            r["factory_B_mono"] = loss(lambda lo, hi: power(w.mean(1), sr, lo, hi), lambda lo, hi: (power(da, sr, lo, hi) ** .5 + power(dB_, sr, lo, hi) ** .5) ** 2, sr)
            res[f"cab/{p}/{sr}"] = r

    # K1, K2, K6: guitar
    names = list(b.inputs["check"])
    jobs = {}
    for sr, n in itertools.product((44100, 48000, 96000), names): b.di("check", n, sr)
    for sr, n, i in itertools.product((44100, 48000, 96000), names, range(4)):
        rigs = {m: single(m) for m in sorted({m for p in PAIRS.values() for m in p[:2]})} | {p: blend(p) for p in PAIRS}
        for k, (s, c) in rigs.items():
            def job(sr=sr, n=n, i=i, k=k, s=s, c=c):
                x = b.run(f"g-{sr}-{n}-{i}-{k}", b.di("check", n, sr), {**s, **amp(i)}, c)[1]
                return lufs(x, sr), true_peak(x), 20 * np.log10(np.abs(x).max()), float(np.abs(x[:, 0] - x[:, 1]).max())
            jobs[sr, n, i, k] = job
    got = many(jobs)
    for (sr, n, i, k), v in got.items(): res[f"guitar/{sr}/{n}/{AMPS[i]}/{k}"] = v

    # K7, K9: the first sound of an opened project, save -> load -> save. K8: the amp is switched while playing.
    for p, (ma, mb, main) in PAIRS.items():
        for a in main:
            i, n = AMPS.index(a), MAIN_DI[a]
            src = b.di("check", n)
            s, c = blend(p)
            f1, f2 = b.work / f"s1-{p}-{a}.xml", b.work / f"s2-{p}-{a}.xml"
            _, warm, log = b.run("st1", src, {**s, **amp(i)}, c, ["--fixture-out", f1, "--state-check", "--alloc-check"])
            _, again, _ = b.run("st2", src, None, (), ["--fixture-in", f1, "--fixture-out", f2])
            _, cold, _ = b.run("st3", src, None, (), ["--fixture-in", f1, "--warmup-sec", "0"])
            h = 24000
            kv = dict(l.split("\t")[:2] for l in log.splitlines() if l.startswith(("state_check_", "alloc_check_")) and "\t" in l)
            res[f"state/{p}/{a}"] = {"reopened_minus_saved_dB": db(np.mean((again - warm) ** 2)) - db(np.mean(warm ** 2)), "same_xml": f1.read_bytes() == f2.read_bytes(), "check": kv,
                                     "first_half_second_dB": db(np.mean(cold[:h] ** 2)) - db(np.mean(warm[:h] ** 2)),
                                     "first_50ms_dB": db(np.mean(cold[:2400] ** 2)) - db(np.mean(warm[:2400] ** 2)), "warm_first_50ms": db(np.mean(warm[:2400] ** 2)),
                                     "cold_minus_warm_dB": db(np.mean((cold - warm) ** 2)) - db(np.mean(warm ** 2))}
        n = MAIN_DI[main[0]]
        src = b.di("check", n)
        for frm, to in ((0, 1), (1, 2), (2, 3), (3, 0)):
            row = {}
            for k, (s, c) in {ma: single(ma), mb: single(mb), "blend": blend(p)}.items():
                _, x, _ = b.run("sw", src, {**s, **amp(frm)}, c, ["--automate-env", f"ampChannel=0:{frm}:1,5:{to}:1"])
                old, new = (b.run("sw1", src, {**s, **amp(v)}, c)[1] for v in (frm, to))
                j = lambda v: np.abs(np.diff(v[:, 0], 2))[int(4.99 * 48000):int(5.2 * 48000)].max()
                t = slice(6 * 48000, None)
                row[k] = {"level_after_dB": lufs(x[t], 48000) - lufs(new[t], 48000), "jump": j(x) / max(j(old), j(new))}
            res[f"switch/{p}/{AMPS[frm]}>{AMPS[to]}"] = row
    (b.work / "check.json").write_text(json.dumps(res, indent=1, default=float))
    report(res)


def report(res):
    for k, v in res.items():
        if not k.startswith("guitar/"): print(k, json.dumps(v, default=lambda o: float(o)) if not isinstance(v, dict) else {a: (np.round(c, 3).tolist() if isinstance(c, (tuple, list)) else round(c, 4) if isinstance(c, float) else c) for a, c in v.items()})
    g = lambda *a: res["guitar/" + "/".join(map(str, a))]
    names = sorted({k.split("/")[2] for k in res if k.startswith("guitar/")})
    for p, (x, y, main) in PAIRS.items():
        for a, n in itertools.product(AMPS, names):
            row = []
            for sr in (44100, 48000, 96000):
                A, B, M = g(sr, n, a, x), g(sr, n, a, y), g(sr, n, a, p)
                row.append((A[0], B[0], M[0], M[0] - (A[0] + B[0]) / 2, A[1], B[1], M[1], M[1] - max(A[1], B[1])))
            d = [r[3] for r in row]
            print(f"pair {p} {a:6} {n:7}{'*' if a in main else ' '} 48k LUFS {row[1][0]:.1f} {row[1][1]:.1f} {row[1][2]:.1f} K1 {d[1]:+.2f} | TP {row[1][4]:.1f} {row[1][5]:.1f} {row[1][6]:.1f} K2 {max(r[7] for r in row):+.2f} | K6 {d[0] - d[1]:+.2f} {d[2] - d[1]:+.2f}")


def listen(b, out):
    """Per folder: both singles, the blend and a hidden repeat of one of them, in random order."""
    out = pathlib.Path(out)
    out.mkdir(parents=True, exist_ok=True)
    rng = secrets.SystemRandom()
    rows = []
    for p, a, folder in (("1", "RHYTHM", "1-ритм"), ("R", "RHYTHM", "2-ритм-замена"), ("2", "RHYTHM", "3-мягкий-верх"), ("2", "CLEAN", "4-чистый"), ("3", "LEAD", "5-соло")):
        src = b.di("check", MAIN_DI[a])
        x, y, _ = PAIRS[p]
        takes = {"A " + x: single(x), "B " + y: single(y), "A+B": blend(p)}
        audio = {k: b.run("l", src, {**s, **amp(AMPS.index(a))}, c)[1] for k, (s, c) in takes.items()}
        gain = {k: -23 - lufs(v, 48000) for k, v in audio.items()}
        order = [*takes, rng.choice(list(takes))]
        rng.shuffle(order)
        (out / folder).mkdir(exist_ok=True)
        made = []
        for i, k in enumerate(order, 1):
            v = audio[k] * 10 ** (gain[k] / 20)
            fade = np.linspace(1, 0, 4800)[:, None]
            v[-4800:] *= fade
            f = out / folder / f"{i}.wav"
            write24(f, 48000, v)
            got = subprocess.run(["ffmpeg", "-nostats", "-i", f, "-af", "ebur128=peak=true", "-f", "null", "-"], capture_output=True, text=True).stderr
            made.append((float(got.rsplit("I:", 1)[1].split()[0]), float(got.rsplit("Peak:", 1)[1].split()[0])))
            rows.append([folder, i, k, "повтор" if order.count(k) == 2 else "", f"{gain[k]:+.2f}", hashlib.sha256(f.read_bytes()).hexdigest()])
        l = [m[0] for m in made]
        print(f"{folder}: 4 files, ffmpeg LUFS spread {max(l) - min(l):.1f}, highest true peak {max(m[1] for m in made):.1f} dBTP")
    with open(out / "key.csv", "w", newline="") as f:
        csv.writer(f).writerows([["папка", "файл", "что это", "повтор", "усиление, дБ", "sha256"], *rows])


if __name__ == "__main__":
    mode, render, inputs, work, *rest = sys.argv[1:]
    bench = Bench(render, inputs, work)
    {"fit": fit, "check": check, "listen": listen, "report": lambda b: report(json.loads((b.work / "check.json").read_text()))}[mode](bench, *rest)
