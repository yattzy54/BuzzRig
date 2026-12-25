"""11-cab-motor: the prototype against its limits, against today's DYNAMICS, and listening pairs.

python 11-cab-motor.py limits <workdir>
python 11-cab-motor.py compare <buzzrig_render> <workdir>
python 11-cab-motor.py pairs <buzzrig_render> <di-dir> <workdir> <listening-dir>
"""
import ctypes, hashlib, pathlib, random, subprocess, sys, time
import numpy as np
from scipy.io import wavfile
from scipy.signal import fftconvolve, lfilter, resample_poly

HERE = pathlib.Path(__file__).resolve().parent
RATE = 48000
OPEN = (71.2, 0.64, 0.0)
CLOSED = (100.7, 0.905, 0.99)  # 11-cab-excursion: computed, not measured
G22 = 0.136 * 22  # mm of static travel at 22 V peak (30 W into 8 ohm), Yeh's scale
TAU = 0.87e-3 / 6.5


def build(work):
    lib = work / "motor.dylib"
    subprocess.run(["c++", "-std=c++17", "-O3", "-Wall", "-shared", "-fPIC", str(HERE / "11-cab-motor.cpp"), "-o", str(lib)], check=True)
    fn = ctypes.CDLL(str(lib)).motor
    ptr = ctypes.POINTER(ctypes.c_float)
    fn.argtypes = [ptr, ptr, ptr, ctypes.c_int] + [ctypes.c_double] * 5 + [ctypes.c_int]

    def run(u, g, cab=OPEN, parts=7, rate=RATE):
        u = np.ascontiguousarray(u, np.float32)
        d, x = np.empty_like(u), np.empty_like(u)
        f0, q, alpha = cab
        fn(u.ctypes.data_as(ptr), d.ctypes.data_as(ptr), x.ctypes.data_as(ptr), len(u), rate, g / (1 + alpha), f0, q, alpha, parts)
        return d.astype(np.float64), x.astype(np.float64)
    return run


def db(x):
    return 20 * np.log10(np.abs(x) + 1e-20)


def rms(x):
    return np.sqrt(np.mean(np.square(x)))


def tone(parts, seconds=2, rate=RATE):
    t = np.arange(int(seconds * rate)) / rate
    return sum(a * np.sin(2 * np.pi * f * t) for f, a in parts)


def lines(y, rate=RATE):
    """Complex amplitude per 1 Hz over the last second."""
    return np.fft.rfft(y[-rate:]) * 2 / rate


def pressure(f, cab=OPEN):
    f0, q, _ = cab
    r = np.asarray(f, float) / f0
    return r * r / np.hypot(1 - r * r, r / q) / np.hypot(1, 2 * np.pi * np.asarray(f, float) * TAU)


def harmonics(y, f, cab=OPEN, weighted=True):
    s = np.abs(lines(y))
    n = np.arange(1, min(10, 20000 // f) + 1)
    a = s[n * f] * (pressure(n * f, cab) if weighted else 1)
    return db(a[1] / a[0]), db(a[2] / a[0]), db(np.sqrt(np.sum(a[1:] ** 2)) / a[0])


def scale_to(run, u, mm, cab=OPEN, parts=7):
    """g that gives the wanted peak travel on this signal."""
    lo, hi = 1e-3, 200.0
    for _ in range(40):
        mid = np.sqrt(lo * hi)
        if np.abs(run(u, mid, cab, parts)[1]).max() < mm:
            lo = mid
        else:
            hi = mid
    return lo


def limits(work):
    run = build(work)
    out = lambda u, g, cab=OPEN, parts=7: u + run(u, g, cab, parts)[0]
    verdict = lambda ok: "PASS" if ok else "FAIL"

    worst = max(db(rms(run(tone([(f, 0.01)]), G22)[0][RATE:]) / rms(tone([(f, 0.01)]))) for f in (41, 70, 82, 200, 1000, 5000))
    print(f"P1 small signal (-40 dB): worst correction {worst:.1f} dB  {verdict(worst <= -40)}")

    worst = -200
    for sig in ([(82, 0.7), (1000, 0.25)], [(55, 0.6), (9001, 0.3)], [(82, 0.35), (123, 0.35), (165, 0.3)]):
        u = tone(sig)
        g = scale_to(run, u, 3.0)
        ref = resample_poly(run(resample_poly(u, 4, 1), g, rate=4 * RATE)[0], 1, 4)
        diff = np.fft.rfft((run(u, g)[0] - ref)[-RATE:])[20:18001]
        full = np.fft.rfft(u[-RATE:])
        err = db(np.linalg.norm(diff) / np.linalg.norm(full))
        worst = max(worst, err)
        print(f"   {[f for f, _ in sig]} Hz: 48 k against 192 k {err:.1f} dB")
    s = np.abs(lines(out(tone([(55, 0.6), (9001, 0.3)]), scale_to(run, tone([(55, 0.6), (9001, 0.3)]), 3.0))))
    wanted = {abs(m * 9001 + n * 55) for m in range(3) for n in range(-60, 61)} | {55 * n for n in range(440)}
    stray = max(s[f] for f in range(20, 20000) if f not in wanted)
    stray = db(stray / s[9001])
    print(f"P2 aliasing: against 192 k {worst:.1f} dB, stray line at 55+9001 Hz {stray:.1f} dBc  {verdict(worst <= -60 and stray <= -80)}")

    print("\nPressure harmonics, open cabinet, sine of 22 V peak: H2 / H3 / THD dB (Yeh's measurement beside)")
    yeh = {70: (-11, -13, -9), 100: (-27, -29, -25), 140: (-36, -47, -36), 200: (-40, -49, -39), 400: (-40, -46, -39)}
    print("| Hz | Yeh | Kms+Bl+L | Kms | Bl | L+reluctance | peak x, mm |\n|---|---|---|---|---|---|---|")
    thd = {}
    for f, ref in yeh.items():
        u = tone([(f, 1.0)])
        cells = ["{:.0f} / {:.0f} / {:.0f}".format(*harmonics(out(u, G22, parts=p), f)) for p in (7, 1, 2, 4)]
        thd[f] = harmonics(out(u, G22), f)[2]
        print(f"| {f} | {ref[0]} / {ref[1]} / {ref[2]} | {cells[0]} | {cells[1]} | {cells[2]} | {cells[3]} | "
              f"{np.abs(run(u, G22)[1][RATE:]).max():.1f} |")
    print(f"P3 THD 200, 400 Hz: {thd[200]:.1f}, {thd[400]:.1f} dB  {verdict(max(thd[200], thd[400]) <= -35)}")
    print(f"P4 THD 70, 100 Hz: {thd[70]:.1f}, {thd[100]:.1f} dB  {verdict(thd[70] <= -6 and thd[100] <= -22)}")

    print("\nTwo tones 82 Hz (0.7) + 1 kHz (0.25), sidebands of 1 kHz at +-82/164 Hz, dBc")
    u = tone([(82, 0.7), (1000, 0.25)])
    for name, cab in (("open", OPEN), ("closed", CLOSED)):
        for mm in (3.0, 4.5):
            g = scale_to(run, u, mm, cab)
            row = []
            for parts in (7, 1, 2, 4):
                s = np.abs(lines(out(u, g, cab, parts))) * pressure(np.arange(RATE // 2 + 1), cab)
                row.append(db(np.sqrt(sum(s[f] ** 2 for f in (836, 918, 1082, 1164))) / s[1000]))
            tag = f"P5 {verdict(row[0] <= -20)}" if mm == 3.0 else ""
            print(f"  {name} {mm} mm: all {row[0]:.1f}, Kms {row[1]:.1f}, Bl {row[2]:.1f}, L {row[3]:.1f}  {tag}")

    finite, growth, dcMax = True, 1.0, -200.0
    g = scale_to(run, tone([(55, 1.0)]), 4.5)
    for cab in (OPEN, CLOSED):
        for f in (30, 41, 55, 82, 110, 200, 1000, 5000):
            d, x = run(tone([(f, 10 ** (18 / 20))], 4), g, cab)
            finite &= bool(np.isfinite(d).all() and np.abs(d).max() < 200)
            growth = max(growth, np.abs(x[2 * RATE:]).max() / np.abs(x[:2 * RATE]).max())
            dcMax = max(dcMax, db(np.mean(d[-RATE:])))
    print(f"\nP6 +18 dB, 4.5 mm: finite {finite}, travel late/early {growth:.3f}, DC of correction {dcMax:.1f} dBFS  "
          f"{verdict(finite and growth <= 1.001 and dcMax < -60)}")

    print("\nFundamental against the linear model at 3 mm peak: gain dB / phase deg")
    worstGain, worstPhase = 0, 0
    for name, cab in (("open", OPEN), ("closed", CLOSED)):
        row = []
        for f in (41, 55, 70, 82, 100, 140, 200, 400):
            u = tone([(f, 0.7)])
            r = lines(out(u, scale_to(run, u, 3.0, cab), cab))[f] / lines(u)[f]
            worstGain, worstPhase = max(worstGain, abs(db(r))), max(worstPhase, abs(np.degrees(np.angle(r))))
            row.append(f"{f}: {db(r):+.1f}/{np.degrees(np.angle(r)):+.0f}")
        print(f"  {name}: " + ", ".join(row))
    print(f"P7 worst {worstGain:.1f} dB, {worstPhase:.0f} deg  {verdict(worstGain <= 3 and worstPhase <= 20)}")

    impulse = np.zeros(4096)
    impulse[0] = 1.0
    d = run(impulse, G22, CLOSED)[0]
    u = tone([(82, 0.5), (1000, 0.3)], 60)
    best = 1e9
    for _ in range(5):
        t = time.perf_counter()
        run(u, G22, CLOSED)
        best = min(best, time.perf_counter() - t)
    print(f"\nP8 first sample of an impulse {abs(1 + d[0]):.3f} (latency 0); CPU {best / 60 * 100:.3f} % of real time per channel, "
          f"best of 5 {verdict(best / 60 <= 0.005)}")


def render(binary, work, x, extra, options=()):
    src, dst = work / "in.wav", work / "out.wav"
    wavfile.write(src, RATE, np.asarray(x, np.float32))
    subprocess.run([str(binary), "--in", str(src), "--out", str(dst), "--quiet", "--block", "128", "--set", "odOn=0", *options,
                    *[a for e in extra for a in ("--set", e)]], check=True, capture_output=True)
    rate, y = wavfile.read(dst)
    assert rate == RATE
    y = y.astype(np.float64) / (np.iinfo(y.dtype).max if y.dtype.kind == "i" else 1.0)
    return y if y.ndim == 2 else np.c_[y, y]


AMP_OFF, CAB_OFF = ["ampSecOn=0"], ["cabSecOn=0"]
CABS = {"closed": ([], (), CLOSED), "open": (["cabBOn=0"], ("--cab-preset", "A=0"), OPEN)}


def cab_ir(binary, work, extra, options=()):
    """Without the latency of the render: the head has it already."""
    imp = np.zeros(RATE)
    imp[0] = 0.5
    return render(binary, work, imp, AMP_OFF + extra, (*options, "--compensate-latency")) / 0.5


def cab_alone(binary, work, ir):
    """The cab section of the render without the linear stages around it, which the head already has."""
    imp = np.zeros(RATE)
    imp[0] = 0.5
    rest = np.fft.rfft(render(binary, work, imp, AMP_OFF + CAB_OFF, ("--compensate-latency",)) / 0.5, 4 * RATE, axis=0)
    floor = 1e-8 * np.max(np.abs(rest)) ** 2
    return np.fft.irfft(np.fft.rfft(ir, 4 * RATE, axis=0) * np.conj(rest) / (np.abs(rest) ** 2 + floor), axis=0)[:RATE]


def through(ir, x):
    return np.stack([fftconvolve(x[:, c], ir[:, c])[:len(x)] for c in range(2)], 1)


def correction(run, x, g, cab):
    return np.stack([run(x[:, c], g, cab)[0] for c in range(2)], 1)


def compare(binary, work):
    run = build(work)
    name = "closed"
    extra, options, cab = CABS[name]
    ir = cab_ir(binary, work, extra, options)
    signals = {"82 Hz + 1 kHz": [(82, 0.25), (1000, 0.09)], "power chord 82+123+165": [(82, 0.12), (123, 0.12), (165, 0.1)],
               "55 Hz": [(55, 0.3)], "400 Hz": [(400, 0.3)]}
    print("Default closed cabinet, amp off, the same tone at the cabinet input. Everything that is not an input "
          "frequency, dB to the input frequencies (20 Hz-20 kHz)")
    print("| signal | today 0 % (check) | today 60 % | today 100 % | motor 3 mm | motor 4.5 mm |\n|---|---|---|---|---|---|")
    for label, sig in signals.items():
        u = tone(sig)
        x = np.c_[u, u]

        def residual(y):
            s = np.abs(lines(y[:, 0]))[20:20001]
            keep = np.array([f - 20 for f, _ in sig])
            rest = s.copy()
            rest[keep] = 0
            return db(np.linalg.norm(rest) / np.linalg.norm(s[keep]))
        cells = [residual(render(binary, work, x, AMP_OFF + extra + [f"cabDynamics={a}"])) for a in (0, 60, 100)]
        cells += [residual(through(ir, x + correction(run, x, scale_to(run, u, mm, cab), cab))) for mm in (3.0, 4.5)]
        print(f"| {label} | " + " | ".join(f"{c:.1f}" for c in cells) + " |")


def loudness(y):
    """BS.1770 K-weighting at 48 kHz, ungated."""
    y = lfilter([1.53512485958697, -2.69169618940638, 1.19839281085285], [1, -1.69065929318241, 0.73248077421585], y, axis=0)
    y = lfilter([1.0, -2.0, 1.0], [1, -1.99004745483398, 0.99007225036621], y, axis=0)
    return 10 * np.log10(np.sum(np.mean(np.square(y), axis=0)) + 1e-20) - 0.691


def pairs(binary, di, work, out):
    run = build(work)
    out.mkdir(parents=True, exist_ok=True)
    rng = random.SystemRandom()
    key = ["set;file;variant"]
    print("| set | amp out peak, dBFS | pipeline check, dB | variant | correction, dB | peak x, mm | peak of the amp as V | "
          "against off after loudness match, dB |\n|---|---|---|---|---|---|---|---|")
    number = 0
    for name in ("DI_A01", "DI_B02"):
        rate, src = wavfile.read(di / f"{name}.wav")
        assert rate == RATE
        src = src.astype(np.float64) / (np.iinfo(src.dtype).max if src.dtype.kind == "i" else 1.0)
        src = src[:12 * RATE]
        print(f"<!-- {name} {hashlib.sha256((di / f'{name}.wav').read_bytes()).hexdigest()} -->")
        for amp, cabName in ((1, "closed"), (3, "closed"), (1, "open")):
            number += 1
            extra, options, cab = CABS[cabName]
            chain = [f"ampChannel={amp}"] + extra
            head = render(binary, work, src, chain + CAB_OFF, options)
            ir = cab_ir(binary, work, extra, options)
            off = render(binary, work, src, chain, options)
            alone = cab_alone(binary, work, ir)
            check = db(rms((through(alone, head) - off)[RATE:]) / rms(off[RATE:]))
            variants = {"off": off, "today 60 %": render(binary, work, src, chain + ["cabDynamics=60"], options),
                        "today 100 %": render(binary, work, src, chain + ["cabDynamics=100"], options)}
            info = {}
            peak = np.abs(head[:, 0]).max()
            # The loudest sample of the amp as 40 V at the speaker (loud), or the cone brought to 3 mm (far beyond).
            for label, g in (("motor 40 V", 0.136 * 40 / peak), ("motor 3 mm", scale_to(run, head[:, 0], 3.0, cab))):
                d = correction(run, head, g, cab)
                variants[label] = off + through(alone, d)
                travel = np.abs(run(head[:, 0], g, cab)[1]).max()
                info[label] = (db(rms(d) / rms(head)), travel, g / 0.136 * peak)
            target = loudness(off)
            matched = {k: v * 10 ** ((target - loudness(v)) / 20) for k, v in variants.items()}
            trim = min(1.0, 0.98 / max(np.abs(v).max() for v in matched.values()))
            names = list(matched)
            rng.shuffle(names)
            folder = out / f"set{number}_{name}_amp{amp}_{cabName}"
            folder.mkdir(exist_ok=True)
            for letter, variant in zip("ABCDE", names):
                wavfile.write(folder / f"{letter}.wav", RATE, (matched[variant] * trim).astype(np.float32))
                key.append(f"{folder.name};{letter}.wav;{variant}")
            for variant in variants:
                if variant != "off":
                    corr = "{0:.1f} | {1:.2f} | {2:.0f}".format(*info[variant]) if variant in info else "- | - | -"
                    print(f"| {folder.name} | {db(np.abs(head).max()):.1f} | {check:.0f} | {variant} | {corr} | "
                          f"{db(rms(matched[variant] - matched['off']) / rms(matched['off'])):.1f} |")
    (out / "key.csv").write_text("\n".join(key) + "\n")


if __name__ == "__main__":
    mode, args = sys.argv[1], [pathlib.Path(a) for a in sys.argv[2:]]
    args[-1 if mode == "limits" else 1].mkdir(parents=True, exist_ok=True)
    {"limits": limits, "compare": compare, "pairs": pairs}[mode](*args)
    for p in (args[0] if mode == "limits" else args[1 if mode == "compare" else 2]).glob("*.*"):
        if p.name in ("in.wav", "out.wav"):
            p.unlink()
