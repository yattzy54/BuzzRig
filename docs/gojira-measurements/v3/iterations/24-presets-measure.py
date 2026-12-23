#!/usr/bin/env python3
"""24-presets: loudness bench for the factory programs of BuzzRig (offline, no host).

  python 24-presets-measure.py --bin <build> --di <folder with DI_*.wav> --work <scratch> [--out results.txt] [phase ...]

Phases (default: all): selftest base indep dirty hot limiter start local
Needs numpy, scipy, soundfile, ffmpeg; <build> holds buzzrig_render and buzzrig_presets_probe (24-presets-probe-cmake.txt).

Criteria, written before the first measurement:
  M1 meter      EBU Tech 3341 style cases: LUFS error <= 0.1 LU, true peak error +0.2 / -0.4 dB;
                against ffmpeg ebur128 on the DI: <= 0.1 LU
  M2 repeat     two buzzrig_render runs of one program: identical SHA-256
  M3 indep      Q -> P in one instance, at rest (warm-up, reset, render) against P in a new instance: identical samples
  M4 dirty      every parameter moved off its default, then P: every parameter that shapes the sound of P is back,
                except those that belong to the user (R29, kAbSharedParams)
  M5 tail       Q plays, P is applied between two blocks, then silence: 0.5-2.0 s after the switch <= -70 dBFS RMS
  M6 hot        the same, but the DI goes on: |LUFS - LUFS of P in a new instance| <= 0.2 LU
  M7 offline    network denied: identical samples
  M8 local      a NAM / IR file of the user in the slots does not change the program: identical samples
  M10 limiter   second table, limOn=1, Ceiling -1 dBFS: the meter agrees with the output ratio (limiter on / off) at the
                loudest sample to 0.1 dB, checked where it works (control: Output Gain +18 dB)
  M11 level     (with the bank, before its first run) mean LUFS-I of the four DI -23.5 +/- 0.5 for the driven programs; clean and
                ambient -25.5 +/- 1.5 as the mean of A01 and B01; inside a category at most 2 LU on every DI; true peak <= -3 dBTP
  M9 cold       first render without warm-up: |dLUFS| <= 0.1 LU
"""
import argparse, collections, concurrent.futures, hashlib, os, re, subprocess, sys
import numpy as np, soundfile as sf
from scipy.signal import lfilter, resample_poly

DIS = ["A01", "A04", "B01", "B02"]
SEG = (5.0, 20.0)          # start, length in seconds
TAIL = 4.0
CATEGORY = {0: "rhythm", 1: "rhythm", 2: "ambient", 3: "lead", 4: "breakdown", 5: "breakdown", 6: "lead", 7: "user model", 8: "user model",
            9: "rhythm", 10: "rhythm", 11: "breakdown", 12: "breakdown", 13: "lead", 14: "lead", 15: "clean", 16: "clean", 17: "ambient"}
SOFT = {"clean", "ambient"}   # they follow the level of the playing
USER = {7, 8}                 # play the NAM and the IR of the user
KNEE = 0.98                # replaced in main() by kClipKnee of the source


# ---- BS.1770-4 ------------------------------------------------------------------------------------------------------
def k_filters(fs):
    """Pre-filter and RLB filter for any rate (analogue prototypes of the 48 kHz table)."""
    f0, g, q = 1681.974450955533, 3.999843853973347, 0.7071752369554196
    k = np.tan(np.pi * f0 / fs); vh = 10 ** (g / 20); vb = vh ** 0.4996667741545416
    a0 = 1 + k / q + k * k
    b1 = np.array([(vh + vb * k / q + k * k), 2 * (k * k - vh), (vh - vb * k / q + k * k)]) / a0
    a1 = np.array([1, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0])
    f0, q = 38.13547087602444, 0.5003270373238773
    k = np.tan(np.pi * f0 / fs); a0 = 1 + k / q + k * k
    return (b1, a1), (np.array([1.0, -2.0, 1.0]), np.array([1, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0]))


def lufs(x, fs):
    """Integrated loudness of x[n, channels], L/R weights 1: 400 ms blocks, 75 % overlap, -70 LUFS and -10 LU gates."""
    y = np.asarray(x, float)
    for b, a in k_filters(fs):
        y = lfilter(b, a, y, axis=0)
    step = int(round(0.1 * fs)); win = 4 * step
    c = np.vstack([np.zeros((1, y.shape[1])), np.cumsum(y * y, axis=0)])
    starts = np.arange(0, len(y) - win + 1, step)
    if len(starts) == 0:
        return -np.inf
    z = ((c[starts + win] - c[starts]) / win).sum(axis=1)
    with np.errstate(divide="ignore"):
        l = -0.691 + 10 * np.log10(z)
    keep = l > -70
    if not keep.any():
        return -np.inf
    rel = -0.691 + 10 * np.log10(z[keep].mean()) - 10
    return float(-0.691 + 10 * np.log10(z[keep & (l > rel)].mean()))


db = lambda v: 20 * np.log10(max(float(v), 1e-15))
rms = lambda x: db(np.sqrt(np.mean(np.asarray(x, float) ** 2)))
true_peak = lambda x: db(np.abs(resample_poly(np.asarray(x, float), 8, 1, axis=0, window=("kaiser", 9.0))).max())


def clip_db(y):
    """Reduction of the output safety clipper at the largest sample: softClip() of BuzzRigProcessor.cpp inverted."""
    y = float(y); rng = 1.0 - KNEE
    if y <= KNEE: return 0.0
    return db(y) - db(KNEE + rng * np.arctanh(min((y - KNEE) / rng, 1 - 1e-7)))


# ---- helpers --------------------------------------------------------------------------------------------------------
class Bench:
    def __init__(s, a):
        s.render, s.probe = (os.path.join(a.bin, n) for n in ("buzzrig_render", "buzzrig_presets_probe"))
        s.work, s.di, s.prev, s.log = a.work, a.di, a.prev, open(a.out, "w")
        os.makedirs(s.work, exist_ok=True)
        s.home = os.path.join(s.work, "home"); os.makedirs(s.home + "/tmp", exist_ok=True)
        # An empty home: no TONE3000 token, no settings.json, no cached models.
        s.env = dict(os.environ, HOME=s.home, CFFIXED_USER_HOME=s.home, TMPDIR=s.home + "/tmp/")
        s.pool = concurrent.futures.ThreadPoolExecutor(5)
        s.fresh = {}
        s.verdicts = []

    def say(s, t=""):
        print(t, flush=True); s.log.write(t + "\n"); s.log.flush()

    def verdict(s, name, ok, text):
        v = ok if isinstance(ok, str) else ("PASS" if ok else "FAIL")
        s.verdicts.append((name, v, text)); s.say(f"{name}: {v} · {text}")

    def p(s, name): return os.path.join(s.work, name)

    def cmd(s, args, offline=False):
        if offline:
            args = ["sandbox-exec", "-p", "(version 1)(allow default)(deny network*)"] + args
        r = subprocess.run(["nice", "-n", "10"] + args, env=s.env, capture_output=True, text=True)
        if r.returncode:
            raise RuntimeError(" ".join(args) + "\n" + r.stderr[-2000:])
        return r.stdout

    def seg(s, d, length=SEG[1]):
        f = s.p(f"di_{d}_{length:g}.wav")
        if not os.path.exists(f):
            x, fs = sf.read(os.path.join(s.di, f"DI_{d}.wav"), dtype="float32", always_2d=True,
                            start=int(SEG[0] * 48000), frames=int(length * 48000))
            assert fs == 48000
            sf.write(f, x, fs, subtype="FLOAT")
        return f

    def run(s, d, seq, *extra, length=10.0, keep=False):
        """Probe render; returns the samples."""
        f = s.p("r_%s.wav" % hashlib.md5(repr((d, seq, extra, length)).encode()).hexdigest()[:12])
        s.cmd([s.probe, "--in", s.seg(d, length), "--out", f, "--seq", seq, *map(str, extra)])
        x, _ = sf.read(f, dtype="float32", always_2d=True)
        if not keep: os.unlink(f)
        return x

    def rend(s, d, p, *extra, length=10.0):
        """The same through buzzrig_render, one program in a new instance."""
        f = s.p("q_%s.wav" % hashlib.md5(repr((d, p, extra, length)).encode()).hexdigest()[:12])
        s.cmd([s.render, "--in", s.seg(d, length), "--out", f, "--program", str(p), "--quiet", *extra])
        x, _ = sf.read(f, dtype="float32", always_2d=True); os.unlink(f)
        return x

    def state(s, seq, *extra):
        f = s.p("s_%s.tsv" % hashlib.md5(repr((seq, extra)).encode()).hexdigest()[:12])
        s.cmd([s.probe, "--seq", seq, "--state", f, *extra])
        return dict(l.rstrip("\n").split("\t") for l in open(f))

    def fresh_state(s, p):
        if p not in s.fresh: s.fresh[p] = s.state(str(p))
        return s.fresh[p]

    def names(s):
        src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../../src/buzzrig/BuzzRigProcessor.cpp")).read()
        body = src.split("factoryPrograms() {", 1)[1].split("return programs;", 1)[0]
        return re.findall(r'\{"([^"]+)", G::', body)


def ffmpeg_i(path):
    r = subprocess.run(["ffmpeg", "-hide_banner", "-nostats", "-i", path, "-af", "ebur128=peak=true:framelog=verbose", "-f", "null", "-"],
                       capture_output=True, text=True).stderr
    return float(re.findall(r"I:\s+(-?[\d.]+) LUFS", r)[-1]), float(re.findall(r"Peak:\s+(-?[\d.]+) dBFS", r)[-1])


def diff(a, b):
    n = min(len(a), len(b))
    return 0.0 if np.array_equal(a, b) else float(np.abs(a[:n].astype(float) - b[:n]).max())


# ---- phases ---------------------------------------------------------------------------------------------------------
def selftest(s):
    s.say("\n## M1 meter")
    def tone(levels, fs=48000, f=1000.0):
        parts = []
        for lv, sec in levels:
            t = np.arange(int(sec * fs)) / fs
            parts.append(10 ** (lv / 20) * np.sin(2 * np.pi * f * t))
        x = np.concatenate(parts); return np.stack([x, x], 1)
    worst = 0
    for name, lv, want in [("sine -23 dBFS, 20 s", [(-23, 20)], -23), ("sine -33 dBFS, 20 s", [(-33, 20)], -33),
                           ("gate -36/-23/-36", [(-36, 10), (-23, 60), (-36, 10)], -23),
                           ("gate -72/-36/-23/-36/-72", [(-72, 10), (-36, 10), (-23, 60), (-36, 10), (-72, 10)], -23),
                           ("steps -26/-20/-26", [(-26, 20), (-20, 20.1), (-26, 20)], -23)]:
        for fs in (44100, 48000, 96000):
            got = lufs(tone(lv, fs), fs); worst = max(worst, abs(got - want))
            s.say(f"{name:28s} {fs:6d} Hz  {got:8.3f} LUFS  want {want}")
    tpw = []
    for ph in (0, 45, 60, 67.5):
        t = np.arange(48000) / 48000
        x = 0.5 * np.sin(2 * np.pi * 12000 * t + np.radians(ph)); x *= np.clip(np.minimum(t, 1 - t) / 0.05, 0, 1)
        e = true_peak(np.stack([x, x], 1)) - db(0.5); tpw.append(e)
        s.say(f"true peak fs/4, phase {ph:5.1f}   sample {db(np.abs(x).max()):7.3f}  true {db(0.5) + e:7.3f} dBTP  want {db(0.5):.3f}")
    ff = []
    for d in DIS:
        f = s.seg(d); x, fs = sf.read(f, always_2d=True); i, tp = ffmpeg_i(f); mine = lufs(x, fs); ff.append(mine - i)
        s.say(f"DI {d}: LUFS {mine:.2f} (ffmpeg {i:.1f}), RMS {rms(x):.2f}, peak {db(np.abs(x).max()):.2f}, true peak {true_peak(x):.2f} (ffmpeg {tp:.1f})"
              f", SHA-256 {hashlib.sha256(open(os.path.join(s.di, f'DI_{d}.wav'), 'rb').read()).hexdigest()[:16]}")
    s.verdict("M1", worst <= 0.1 and max(tpw) <= 0.2 and min(tpw) >= -0.4 and max(map(abs, ff)) <= 0.1,
              f"worst LUFS error {worst:.3f} LU, true peak {min(tpw):+.3f}..{max(tpw):+.3f} dB, against ffmpeg {max(map(abs, ff)):.3f} LU")


def base(s):
    names = s.names(); s.say("\n## Base table, M2 repeat, M7 offline, M9 cold")
    s.say(f"programs in the source: {len(names)}")
    try:
        s.cmd([s.probe, "--seq", str(len(names))]); s.verdict("count", False, "the processor accepts one program more")
    except RuntimeError:
        s.state(str(len(names) - 1)); s.verdict("count", len(names) == len(CATEGORY), f"{len(names)} programs, 0..{len(names) - 1}")
    def one(job):
        n, d, kind = job; out = s.p(f"b_{n}_{d}_{kind}.wav")
        extra = ["--warmup-sec", "0"] if kind == "cold" else []
        s.cmd([s.render, "--in", s.seg(d), "--out", out, "--program", str(n), "--tail-sec", str(TAIL), "--quiet", *extra], offline=kind == "offline")
        x, fs = sf.read(out, dtype="float32", always_2d=True); os.unlink(out)
        body = x[: int(SEG[1] * fs)]
        return job, dict(sha=hashlib.sha256(x.tobytes()).hexdigest(), I=lufs(x, fs), rms=rms(body), pk=db(np.abs(x).max()),
                         tp=true_peak(x), clip=clip_db(np.abs(x).max()), over=int((np.abs(x) > KNEE).sum()), bad=int((~np.isfinite(x)).sum()))
    jobs = [(n, d, k) for n in range(len(names)) for d in DIS for k in ("a", "b", "offline", "cold")]
    r = dict(s.pool.map(one, jobs))
    s.say(f"{'program':44s} {'DI':4s} {'LUFS-I':>7s} {'RMS':>7s} {'peak':>7s} {'dBTP':>7s} {'>knee':>7s} {'clip dB':>7s}  SHA-256")
    for n, name in enumerate(names):
        for d in DIS:
            m = r[n, d, "a"]
            s.say(f"{n} {name:42s} {d:4s} {m['I']:7.2f} {m['rms']:7.2f} {m['pk']:7.2f} {m['tp']:7.2f} {m['over']:7d} {m['clip']:7.2f}  {m['sha'][:12]}")
    if s.prev:
        old = {}
        for l in open(s.prev):
            m = re.match(r"(\d+) .{42} (\w\d\d) .*\s([0-9a-f]{12})$", l.rstrip())
            if m: old[int(m[1]), m[2]] = m[3]
        ch = [j for j in sorted(old) if r[(*j, "a")]["sha"][:12] != old[j]]
        s.verdict("same as previous build", len(old) == len(names) * len(DIS) and not ch, f"{len(old) - len(ch)} of {len(old)} renders identical to {os.path.basename(s.prev)} {ch or ''}")
    I = np.array([[r[n, d, "a"]["I"] for d in DIS] for n in range(len(names))])
    s.say("\nLUFS-I relative to the median program of the DI")
    s.say(f"{'program':44s} " + " ".join(f"{d:>7s}" for d in DIS) + f" {'mean':>7s}  category")
    rel = I - np.median(I, axis=0)
    for n, name in enumerate(names):
        s.say(f"{n} {name:42s} " + " ".join(f"{v:+7.2f}" for v in rel[n]) + f" {rel[n].mean():+7.2f}  {CATEGORY[n]}")
    s.say(f"{'spread max-min, LU':44s} " + " ".join(f"{v:7.2f}" for v in np.ptp(I, axis=0)) + f" {np.ptp(rel.mean(1)):7.2f}")
    wide, off = [], []
    for c in dict.fromkeys(CATEGORY[n] for n in range(len(names))):
        idx = [n for n in CATEGORY if CATEGORY[n] == c]; sp = np.ptp(I[idx], axis=0)
        s.say(f"{'spread in ' + c + ' ' + str(idx) + ', LU':44s} " + " ".join(f"{v:7.2f}" for v in sp))
        wide += [f"{c} {d} {v:.2f}" for d, v in zip(DIS, sp) if v > 2]
        for n in idx:
            got, want, tol = (I[n][[0, 2]].mean(), -25.5, 1.5) if c in SOFT else (I[n].mean(), -23.5, 0.5)
            tp = max(r[n, d, "a"]["tp"] for d in DIS)
            if abs(got - want) > tol or tp > -3: off.append(f"{n}: {got:.2f} LUFS, {tp:.1f} dBTP")
    s.verdict("M11", not wide and not off, f"off the target: {off or 'none'}; more than 2 LU inside a category: {wide or 'none'}")
    s.say(f"{'median program, LUFS':44s} " + " ".join(f"{v:7.2f}" for v in np.median(I, axis=0)))
    jb = [(n, d) for n in range(len(names)) for d in DIS]
    bad = [j for j in jb if r[(*j, "a")]["sha"] != r[(*j, "b")]["sha"]]
    s.verdict("M2", not bad, f"{len(jb) - len(bad)} of {len(jb)} pairs identical {bad or ''}")
    bad = [j for j in jb if r[(*j, "a")]["sha"] != r[(*j, "offline")]["sha"]]
    s.verdict("M7", not bad, f"{len(jb) - len(bad)} of {len(jb)} identical with the network denied {bad or ''}")
    dc = {j: r[(*j, "cold")]["I"] - r[(*j, "a")]["I"] for j in jb}; w = max(dc, key=lambda j: abs(dc[j]))
    same = sum(r[(*j, "a")]["sha"] == r[(*j, "cold")]["sha"] for j in jb)
    s.verdict("M9", abs(dc[w]) <= 0.1, f"worst dLUFS {dc[w]:+.3f} (program {w[0]}, DI {w[1]}), identical samples {same} of {len(jb)}")
    nf = sum(m["bad"] for m in r.values()); s.verdict("finite", nf == 0, f"{nf} non-finite samples in {len(r)} renders")


def indep(s):
    n = len(s.names()); s.say("\n## M3 program P after program Q, at rest (DI A01, B01, 10 s)")
    dis = ["A01", "B01"]
    fr = dict(s.pool.map(lambda j: (j, s.run(j[1], str(j[0]))), [(p, d) for p in range(n) for d in dis]))
    # The probe and the renderer agree on a new instance.
    f = s.p("x.wav"); s.cmd([s.render, "--in", s.seg("A01", 10.0), "--out", f, "--program", "2", "--quiet"])
    s.verdict("probe=render", diff(sf.read(f, dtype="float32")[0], fr[2, "A01"]) == 0, "program 2 in a new instance")
    ctrl = [p for p in range(n) if diff(s.run("A01", f"{p},{p}"), fr[p, "A01"])]
    s.verdict("P->P control", not ctrl, f"differs: {ctrl}")
    pairs = [(q, p) for p in range(n) for q in range(n) if q != p]
    left = collections.defaultdict(lambda: collections.defaultdict(list))   # P -> (id, value) -> [Q]
    for q, p in pairs:
        a, b = s.fresh_state(p), s.state(f"{q},{p}")
        for k in a:
            if a[k] != b[k]: left[p][k, b[k]].append(q)
    res = dict(s.pool.map(lambda j: (j, s.run(j[2], f"{j[0]},{j[1]}")), [(q, p, d) for q, p in pairs for d in dis]))
    bad = 0
    for p in range(n):
        s.say(f"P={p}: dLUFS after Q, max of DI ({', '.join(dis)}); '=' identical samples")
        row = []
        for q in range(n):
            if q == p: continue
            dl = [lufs(res[q, p, d], 48000) - lufs(fr[p, d], 48000) for d in dis]
            same = all(diff(res[q, p, d], fr[p, d]) == 0 for d in dis); bad += not same
            row.append(f"Q{q}:" + ("=" if same else f"{max(dl, key=abs):+.2f}"))
        s.say("   " + "  ".join(row))
    s.verdict("M3", bad == 0, f"{len(pairs) - bad} of {len(pairs)} pairs identical")
    s.say("\nCulprits: one left-over value set on a new instance of P. dLUFS / max sample difference, A01 | B01")
    rows = [(p, k, v, qs) for p in left for (k, v), qs in sorted(left[p].items())]
    def one(row):
        p, k, v, _ = row
        if k.startswith("slot:"):   # only "slot:cabA -> builtin N" occurs: the renderer can load it by itself
            return [s.rend(d, p, "--cab-preset", f"{k[-1]}={v.split()[-1]}") for d in dis]
        return [s.run(d, str(p), "--set", f"{k}={v}") for d in dis]
    silent = collections.defaultdict(list)
    for (p, k, v, qs), xs in zip(rows, s.pool.map(one, rows)):
        m = [(lufs(x, 48000) - lufs(fr[p, d], 48000), diff(x, fr[p, d])) for x, d in zip(xs, dis)]
        if all(e == 0 for _, e in m): silent[p].append(f"{k}={v}"); continue
        g = (lambda t: t) if k.startswith("slot:") else (lambda t: f"{float(t):g}")
        s.say(f"P={p} {k}: {g(s.fresh_state(p)[k])} -> {g(v)}  after {qs}  " + " | ".join(f"{a:+.2f} LU, {b:.3f}" for a, b in m))
    for p in silent: s.say(f"P={p} left over without effect on the sound: {', '.join(silent[p])}")
    # Closure: the left-over values listed above, all together on a new instance, give the samples of Q -> P.
    def whole(j):
        q, p = j; ex = []
        for (k, v), qs in left[p].items():
            if q in qs: ex += ["--cab-preset", f"{k[-1]}={v.split()[-1]}"] if k.startswith("slot:") else ["--set", f"{k}={v}"]
        return j, all(diff(s.rend(d, p, *ex), res[q, p, d]) == 0 for d in dis)
    changed = [(q, p) for q, p in pairs if any(q in qs for qs in left[p].values())]
    open_ = [j for j, ok in s.pool.map(whole, changed) if not ok]
    s.verdict("closure", not open_, f"{len(changed) - len(open_)} of {len(changed)} pairs with left-overs explained by them to the sample {open_ or ''}")


def dirty(s):
    n = len(s.names()); s.say("\n## M4 every parameter moved off its default, then the program (state of the user)")
    keep, st = None, {}
    for p in range(n):
        a, b = s.fresh_state(p), s.state(str(p), "--dirty"); st[p] = b
        d = {k for k in a if a[k] != b[k]}; keep = d if keep is None else keep & d
        s.say(f"P={p}: {len(d)} of {len(a)} parameters not set by the program")
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../../src/buzzrig/BuzzRigProcessor.h")
    h = open(root).read(); ids = dict(re.findall(r'constexpr const char\* (k\w+)\s*= "(\w+)"', h))
    user = {ids[k] for k in re.findall(r"param::(k\w+)", h.split("kAbSharedParams[] = {", 1)[1].split("};", 1)[0])}
    s.say(f"never set by any program ({len(keep)}): {', '.join(sorted(keep))}")
    s.verdict("M4 list", keep == user, f"exactly the {len(user)} parameters of the user, kAbSharedParams (R29) {sorted(keep ^ user) or ''}")
    keep -= user
    jobs = [(p, k) for p in (0, 2) for k in sorted(k for k in keep if not k.startswith('slot:'))]
    ref = {p: s.run("A01", str(p), length=6.0) for p in (0, 2)}
    hit = collections.defaultdict(list)
    for (p, k), x in zip(jobs, s.pool.map(lambda j: s.run("A01", str(j[0]), "--set", f"{j[1]}={st[j[0]][j[1]]}", length=6.0), jobs)):
        if diff(x, ref[p]): hit[p].append((abs(lufs(x, 48000) - lufs(ref[p], 48000)), f"{k}={float(st[p][k]):g} ({lufs(x, 48000) - lufs(ref[p], 48000):+.1f} LU)"))
    for p in hit: s.say(f"P={p} sound changed by one left-over user value, DI A01 6 s: " + ", ".join(t for _, t in sorted(hit[p], reverse=True)))
    s.verdict("M4", not any(hit.values()), f"parameters that survive and change the sound: P=0 {len(hit[0])}, P=2 {len(hit[2])}")


def hot(s):
    n = len(s.names()); L = 5.1; s.say("\n## M5 tail, M6 level right after a hot switch (DI B01, 5.1 s of Q, no reset)")
    # The excerpt ends on a sounding note, so a tail exists at the switch; the control row shows it.
    x, fs = sf.read(s.seg("B01", L)); s.say(f"DI, last 0.1 s before the switch: {rms(x[-4800:]):.1f} dBFS RMS")
    ctl = {p: rms(s.run("B01", str(p), "--tail-sec", "3", length=L)[-120000:-48000]) for p in range(n)}
    s.say("control, the same stop without a switch, 0.5-2.0 s, dBFS RMS: " + " ".join(f"P{p}:{ctl[p]:.0f}" for p in ctl))
    pairs = [(q, p) for p in range(n) for q in range(n) if q != p]
    t = dict(s.pool.map(lambda j: (j, s.run("B01", f"{j[0]},{j[1]}", "--hot", "--silence", length=L)), pairs))
    own = {p: rms(s.run("B01", str(p), "--hot", "--silence", length=L)[24000:96000]) for p in range(n)}
    s.say("silence in a new instance, 0.5-2.0 s, dBFS RMS: " + " ".join(f"P{p}:{own[p]:.0f}" for p in own))
    lv = {j: rms(t[j][24000:96000]) for j in pairs}
    for p in range(n):
        s.say(f"P={p}: " + "  ".join(f"Q{q}:{lv[q, p]:.0f}" for q in range(n) if q != p))
    w = max(lv, key=lv.get); bad = [j for j in pairs if lv[j] > -70]
    s.verdict("M5", not bad, f"{len(bad)} of {len(pairs)} above -70 dBFS, loudest Q{w[0]}->P{w[1]} {lv[w]:.1f} dBFS")
    m = dict(s.pool.map(lambda j: (j, lufs(s.run("B01", f"{j[0]},{j[1]}", "--hot", length=L), 48000)), pairs))
    ref = {p: lufs(s.run("B01", str(p), length=L), 48000) for p in range(n)}
    for p in range(n):
        s.say(f"P={p}: " + "  ".join(f"Q{q}:{m[q, p] - ref[p]:+.2f}" for q in range(n) if q != p))
    dl = {j: m[j] - ref[j[1]] for j in pairs}; w = max(dl, key=lambda j: abs(dl[j]))
    s.verdict("M6", abs(dl[w]) <= 0.2, f"{sum(abs(v) > 0.2 for v in dl.values())} of {len(pairs)} above 0.2 LU, worst Q{w[0]}->P{w[1]} {dl[w]:+.2f} LU")


def limiter(s):
    n = len(s.names()); s.say("\n## M10 limiter: limOn=1, limCeiling=-1 (separate renders; the programs leave the switch to the user)")
    s.say("GR: largest getLimiterReductionDb() of the render, performHousekeeping() after every block.")
    s.say("ratio: largest of 20 log10 |off / on| at the samples of the unlimited render above the ceiling.")
    # Hot DI: the same excerpt normalised to -1 dBFS sample peak, the loudest a clean converter can deliver.
    for d in DIS:
        h = s.p(f"di_{d}hot_{SEG[1]:g}.wav"); x, fs = sf.read(s.seg(d), dtype="float32"); sf.write(h, x * (10 ** (-1 / 20) / np.abs(x).max()), fs, subtype="FLOAT")
    def one(j):
        p, d, gain = j; f = s.p(f"g_{p}_{d}_{gain}.wav"); base = [s.probe, "--in", s.seg(d), "--out", f, "--seq", str(p), "--tail-sec", str(TAIL)]
        s.cmd(base); clean = sf.read(f, dtype="float32")[0]
        g = ["--set", f"outputGain={gain}"]
        s.cmd(base + g); off = sf.read(f, dtype="float32")[0]
        gr = float(s.cmd(base + g + ["--gr", "--set", "limOn=1", "--set", "limCeiling=-1"]).split("\t")[1])
        on = sf.read(f, dtype="float32")[0]; os.unlink(f)
        # The clipper sits behind the limiter in both renders: compare with the level in front of it.
        pre = np.abs(clean).astype(float) * 10 ** (gain / 20); hot = pre > 10 ** (-1 / 20)
        ratio = db((pre[hot] / np.maximum(np.abs(on[hot]), 1e-9)).max()) if hot.any() else 0.0
        return j, dict(gr=gr, ratio=ratio, pk=db(np.abs(clean).max()), same=diff(on, off) == 0, n=int(hot.any(1).sum()))
    cols = DIS + [d + "hot" for d in DIS]
    r = dict(s.pool.map(one, [(p, d, 0) for p in range(n) for d in cols]))
    s.say(f"GR dB / sample peak dBFS without the limiter; 'hot': the DI normalised to -1 dBFS peak")
    s.say("program " + " ".join(f"{d:>13s}" for d in cols) + "   Output Gain left until the limiter works, dB")
    for p in range(n):
        m = [r[p, d, 0] for d in cols]
        s.say(f"P{p}      " + " ".join(f"{x['gr']:5.2f}/{x['pk']:7.2f}" for x in m) + f"   {-1 - max(x['pk'] for x in m[:4]):.1f} (hot DI {-1 - max(x['pk'] for x in m):.1f})")
    hit = sorted({(p, d) for (p, d, _), x in r.items() if x["gr"] > 0})
    s.say(f"programs that reach the limiter: {hit or 'none'}")
    s.say(f"identical samples with the limiter on and off: {sum(x['same'] for x in r.values())} of {len(r)}")
    c = dict(s.pool.map(one, [(p, "B01", 18) for p in range(n)])); err = 0
    for (p, d, _), x in c.items():
        err = max(err, abs(x["gr"] - x["ratio"])); s.say(f"control, Output Gain +18 dB, {d}: P{p} GR {x['gr']:.2f} dB, ratio {x['ratio']:.2f} dB, {x['n']} frames above the ceiling")
    s.verdict("M10", err <= 0.1 and any(x["gr"] > 1 for x in c.values()), f"meter against the output ratio: worst {err:.3f} dB")
    lim = [s.state(str(p), "--dirty") for p in range(n)]
    s.say("limOn=1 before the program, value after it: " + " ".join(f"P{p}:{float(x['limOn']):g}" for p, x in enumerate(lim))
          + f"; limCeiling stays as the user left it: {sorted({float(x['limCeiling']) for x in lim})}")


def start(s):
    n = len(s.names()); s.say("\n## Observation (no criterion was set): silence into a new instance, level of the start itself")
    for p in range(n):
        a, b = s.run("A01", str(p), "--silence", length=6.0), s.run("A01", str(p), "--silence", "--set", "ampSecOn=0", length=6.0)
        m = np.abs(a).max(1); i = int(m.argmax())
        s.say(f"P={p}: peak {db(m.max()):6.1f} dBFS at {i / 48:5.2f} ms, after 100 ms {db(m[4800:].max()):6.1f}; Amp section off: {db(np.abs(b).max()):.0f}")


def local(s):
    n = len(s.names()); s.say("\n## M8 user files in the slots before the program (DI A01, 6 s)")
    nam = os.path.join(s.nam_dir, "wavenet_a1_standard.nam"); ir = s.p("ir.wav")
    x = np.zeros(4800, "float32"); x[0], x[40] = 0.7, -0.4; sf.write(ir, x, 48000, subtype="FLOAT")
    ref = {p: s.run("A01", str(p), length=6.0) for p in range(n)}
    hits = []
    for name, extra in [("NAM in all four amp slots", sum((["--nam", f"{c}={nam}"] for c in range(4)), [])),
                        ("IR in cab A and B", ["--ir", f"A={ir}", "--ir", f"B={ir}"])]:
        row = []
        for p, y in zip(range(n), s.pool.map(lambda p: s.run("A01", str(p), *extra, length=6.0), range(n))):
            same = diff(y, ref[p]) == 0
            if not same and p not in USER: hits.append((name, p))
            row.append(f"P{p}:" + ("=" if same else f"{lufs(y, 48000) - lufs(ref[p], 48000):+.1f}"))
        s.say(f"{name}: " + "  ".join(row) + "  (dLUFS)")
    s.verdict("M8", not hits, f"{2 * (n - len(USER)) - len(hits)} of {2 * (n - len(USER))} unchanged; 7 and 8 are made for these files")


def main():
    global KNEE
    ap = argparse.ArgumentParser()
    for k in ("bin", "di", "work"): ap.add_argument("--" + k, required=True)
    ap.add_argument("--prev", help="results file of an earlier build: compare the SHA-256 of the base table")
    ap.add_argument("--out", default="/dev/null"); ap.add_argument("phase", nargs="*")
    a = ap.parse_args(); a.bin, a.work = os.path.abspath(a.bin), os.path.abspath(a.work)
    s = Bench(a); root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../..")
    s.nam_dir = os.path.join(root, "third_party/NeuralAmpModelerCore/example_models")
    KNEE = float(re.search(r"kClipKnee\s*=\s*([\d.]+)", open(os.path.join(root, "src/buzzrig/BuzzRigProcessor.cpp")).read())[1])
    s.say("# 24-presets · measurement log"); s.say(f"DI {', '.join(DIS)}: {SEG[0]:g}..{SEG[0] + SEG[1]:g} s, + {TAIL:g} s tail; 48 kHz, block 512; clip knee {KNEE}")
    for b in (s.render, s.probe): s.say(f"{os.path.basename(b)} SHA-256 {hashlib.sha256(open(b, 'rb').read()).hexdigest()}")
    ph = {f.__name__: f for f in (selftest, base, indep, dirty, hot, limiter, start, local)}
    for k in a.phase or ph: ph[k](s)
    s.say("\n## Verdicts")
    for v in s.verdicts: s.say(" · ".join(v))


if __name__ == "__main__":
    main()
