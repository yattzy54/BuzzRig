"""11-cab-heat: offline thermal compression of the voice coil, against today's DYNAMICS. Not part of the plugin.

python 11-cab-heat.py tables <workdir>
python 11-cab-heat.py series <buzzrig_render> <workdir>
python 11-cab-heat.py pairs <buzzrig_render> <di-dir> <workdir> <listening-dir>
python 11-cab-heat.py engl <cab-refs-dir>

No thermal measurement of a guitar speaker was found: every thermal constant below is an ASSUMPTION inside a range,
so the numbers say how large the effect can be, not how large it is.
"""
import hashlib, pathlib, random, subprocess, sys
import numpy as np
from scipy.io import wavfile
from scipy.signal import lfilter

RATE, N, HOP = 48000, 8192, 4096
ALPHA = 0.0039                      # copper, 1/K
RE, LE = 7.3, 0.87e-3               # Re: Celestion V30 8 ohm sheet; Le: Klippel's guitar speaker (another one)
F0, QTS, QMS = 71.2, 0.64, 8.0      # Yeh et al.; Qms assumed
QES = 1 / (1 / QTS - 1 / QMS)
NOMINAL = dict(rtv=3.0, rtm=0.7, tv=10.0, tm=1800.0)  # K/W, K/W, s, s: assumed
RANGE = {"fast, well cooled": dict(rtv=2.0, rtm=0.5, tv=3.0, tm=600.0),
         "nominal": NOMINAL,
         "slow, poorly cooled": dict(rtv=4.0, rtm=1.0, tv=20.0, tm=3600.0)}


def impedance(f):
    s = 2j * np.pi * np.maximum(f, 1e-3)
    n = s / (2 * np.pi * F0)
    return RE + LE * s + RE / QES * n / (n * n + n / QMS + 1)


class Coil:
    """Two thermal masses: coil -> magnet -> air."""
    def __init__(self, rtv, rtm, tv, tm):
        self.rtv, self.rtm, self.cv, self.cm = rtv, rtm, tv / rtv, tm / rtm
        self.v = self.m = 0.0       # rise over ambient, K

    def step(self, power, dt):
        flow = (self.v - self.m) / self.rtv
        self.v += dt * (power - flow) / self.cv
        self.m += dt * (flow - self.m / self.rtm) / self.cm


def db(x):
    return 20 * np.log10(np.abs(x) + 1e-20)


def scale_for(cab_in, watts, rs):
    """EMF per unit of the cabinet input that puts `watts` (V^2 / 8 ohm, cold, over the sounding blocks) on the speaker."""
    f = np.fft.rfftfreq(N, 1 / RATE)
    z = impedance(f)
    frames = [cab_in[i:i + N] for i in range(0, len(cab_in) - N + 1, N)]
    loud = max(np.mean(x * x) for x in frames)
    frames = [x for x in frames if np.mean(x * x) > loud * 1e-3]
    v = [np.mean(np.square(np.fft.irfft(np.fft.rfft(x) * z / (rs + z)))) for x in frames]
    return np.sqrt(watts * 8 / np.mean(v))


def run(cab_in, out, emf, rs, coil, linear=True):
    """out (samples x channels) with the hot coil; cab_in (mono) feeds the thermal model. Returns out, dT per hop."""
    f = np.fft.rfftfreq(N, 1 / RATE)
    z = impedance(f)
    win = np.sqrt(np.hanning(N + 1)[:N])     # square-root Hann, 50 % overlap: sums to one
    pad = np.zeros((HOP, out.shape[1]))
    y = np.concatenate([pad, out, pad, pad])
    u = np.concatenate([np.zeros(HOP), cab_in, np.zeros(2 * HOP)]) * emf
    res = np.zeros_like(y)
    temps = []
    for i in range(0, len(u) - N + 1, HOP):
        add = RE * ALPHA * coil.v
        hot = rs + z + add
        cur = np.fft.irfft(np.fft.rfft(u[i:i + N]) / hot)    # circular: good enough for the mean power
        p = (RE + add) * np.mean(cur * cur)
        g = (rs + z) / hot
        res[i:i + N] += np.fft.irfft(np.fft.rfft(y[i:i + N] * win[:, None], axis=0) * g[:, None], axis=0) * win[:, None]
        coil.step(p, HOP / RATE)
        temps.append(coil.v)
    return res[HOP:HOP + len(out)], np.array(temps)


def compression(dt, rs, f):
    z = impedance(np.asarray(f, float))
    return db((rs + z) / (rs + z + RE * ALPHA * dt))


def steady(watts, rs, th):
    """Steady rise for a constant sine of `watts` nominal at 400 Hz (above resonance, coil mostly resistive)."""
    z = impedance(400.0)
    v = np.sqrt(watts * 8)                    # terminal rms, cold
    emf = v * abs(rs + z) / abs(z)
    dt = 0.0
    for _ in range(200):
        add = RE * ALPHA * dt
        p = (RE + add) * abs(emf / (rs + z + add)) ** 2
        dt = 0.5 * dt + 0.5 * p * (th["rtv"] + th["rtm"])
    return dt


def tables(work):
    print("Steady state, 400 Hz sine, nominal thermal set. P = V^2/8 per speaker with a cold coil.")
    print("| P, W | Rs, ohm | dT, K | 72 Hz | 100 Hz | 400 Hz | 1 kHz | 5 kHz |\n|---|---|---|---|---|---|---|---|")
    for watts in (1, 5, 15, 30, 60):
        for rs in (0, 8, 30):
            dt = steady(watts, rs, NOMINAL)
            row = " | ".join(f"{c:.2f}" for c in compression(dt, rs, [72, 100, 400, 1000, 5000]))
            print(f"| {watts} | {rs} | {dt:.0f} | {row} |")
    print("\nConstant 15 W from cold, Rs 8: level at 400 Hz after t; then time of silence until within 0.1 dB")
    print("| set | 1 s | 10 s | 30 s | 3 min | 30 min | back after 30 s play | back after 30 min play | dT after 6 h silence, K |"
          "\n|---|---|---|---|---|---|---|---|---|")
    for name, th in RANGE.items():
        coil, t, marks, z = Coil(**th), 0.0, {}, impedance(400.0)
        emf = np.sqrt(15 * 8) * abs(8 + z) / abs(z)

        def back(c):
            c2, s = Coil(**th), 0.0
            c2.v, c2.m = c.v, c.m
            while -compression(c2.v, 8, 400) > 0.1:
                c2.step(0, 0.1)
                s += 0.1
            return s, c2
        returns = {}
        while t < 1800 - 1e-9:
            add = RE * ALPHA * coil.v
            coil.step((RE + add) * abs(emf / (8 + z + add)) ** 2, 0.1)
            t = round(t + 0.1, 1)
            if t in (1, 10, 30, 180, 1800):
                marks[t] = compression(coil.v, 8, 400)
            if t in (30, 1800):
                returns[t] = back(coil)[0]
        for _ in range(216000):
            coil.step(0, 0.1)
        print(f"| {name} | " + " | ".join(f"{marks[k]:.2f}" for k in (1, 10, 30, 180, 1800)) +
              f" | {returns[30]:.0f} s | {returns[1800] / 60:.1f} min | {coil.v:.3f} |")


def read(path):
    rate, y = wavfile.read(path)
    assert rate == RATE
    y = y.astype(np.float64) / (np.iinfo(y.dtype).max if y.dtype.kind == "i" else 1.0)
    return y if y.ndim == 2 else np.c_[y, y]


def render(binary, work, x, sets):
    src, dst = work / "in.wav", work / "out.wav"
    wavfile.write(src, RATE, np.asarray(x, np.float32))
    subprocess.run([str(binary), "--in", str(src), "--out", str(dst), "--quiet", "--block", "128", "--set", "odOn=0",
                    *[a for e in sets for a in ("--set", e)]], check=True, capture_output=True)
    y = read(dst)
    src.unlink()
    dst.unlink()
    return y


def hits():
    """30 s of palm mutes (two a second), 10 s pause, 30 s again, 60 s pause, 5 s again."""
    t = np.arange(RATE // 2) / RATE
    tone = sum(np.sin(2 * np.pi * 82.41 * k * t) / k for k in range(1, 40))
    hit = tone * np.minimum(1, t / 0.002) * np.exp(-t / 0.12)
    hit *= 0.5 / np.abs(hit).max()
    block = lambda s: np.tile(hit, 2 * s)
    gap = lambda s: np.zeros(s * RATE)
    return np.concatenate([block(30), gap(10), block(30), gap(60), block(5)])


def series(binary, work):
    x = hits()
    stereo = np.c_[x, x]
    # Hit number -> start in seconds: first, 8th, 20th, last of series 1; first and last after 10 s; first after 60 s.
    marks = {"hit 1": 0, "hit 8": 3.5, "hit 20": 9.5, "hit 60": 29.5, "1st after 10 s": 40,
             "last of series 2": 69.5, "1st after 60 s": 130}
    level = lambda y, t: db(np.sqrt(np.mean(y[int(t * RATE):int(t * RATE) + RATE // 4] ** 2)))
    print("Level of a hit, dB to the same hit without the effect. Cabinet input = the series (amp off), default cab.")
    print("| variant | " + " | ".join(marks) + " | dT at the end of series 1 / 2, K |\n|---|" + "---|" * (len(marks) + 1))
    off = render(binary, work, stereo, ["ampSecOn=0"])
    for a in (60, 100):
        y = render(binary, work, stereo, ["ampSecOn=0", f"cabDynamics={a}"])
        print(f"| DYNAMICS {a} % | " + " | ".join(f"{level(y, t) - level(off, t):+.2f}" for t in marks.values()) + " | - |")
    for watts, rs in ((5, 8), (15, 8), (30, 8), (60, 8), (30, 0), (30, 30)):
        emf = scale_for(x, watts, rs)
        for name, th in (RANGE.items() if (watts, rs) == (30, 8) else [("nominal", NOMINAL)]):
            y, temps = run(x, stereo, emf, rs, Coil(**th))
            tv = [temps[int(s * RATE / HOP)] for s in (30, 70)]
            print(f"| heat {watts} W Rs {rs}, {name} | " +
                  " | ".join(f"{level(y, t) - level(stereo, t):+.2f}" for t in marks.values()) +
                  f" | {tv[0]:.0f} / {tv[1]:.0f} |")
    y, _ = run(x, stereo, scale_for(x, 30, 8) * 0, 8, Coil(**NOMINAL))
    print(f"check: no power -> difference to the input {db(np.abs(y - stereo).max()):.0f} dB")


def loudness(y):
    """BS.1770 K-weighting at 48 kHz, ungated."""
    y = lfilter([1.53512485958697, -2.69169618940638, 1.19839281085285], [1, -1.69065929318241, 0.73248077421585], y, axis=0)
    y = lfilter([1.0, -2.0, 1.0], [1, -1.99004745483398, 0.99007225036621], y, axis=0)
    return 10 * np.log10(np.sum(np.mean(np.square(y), axis=0)) + 1e-20) - 0.691


def pairs(binary, di, work, out):
    out.mkdir(parents=True, exist_ok=True)
    rng = random.SystemRandom()
    key = ["set;file;variant"]
    rms = lambda v: np.sqrt(np.mean(v * v))
    print("| set | variant | dT at end, K | LU before match | after match against off, dB | 3 s level drift against off, LU |"
          "\n|---|---|---|---|---|---|")
    for number, (name, amp) in enumerate((("DI_A01", 1), ("DI_B02", 3)), 1):
        rate, src = wavfile.read(di / f"{name}.wav")
        assert rate == RATE
        src = src.astype(np.float64) / (np.iinfo(src.dtype).max if src.dtype.kind == "i" else 1.0)
        src = src if src.ndim == 1 else src[:, 0]
        print(f"<!-- {name} {hashlib.sha256((di / f'{name}.wav').read_bytes()).hexdigest()} -->")
        src = np.tile(src, int(np.ceil(45 * RATE / len(src))))[:45 * RATE]
        chain = [f"ampChannel={amp}"]
        head = render(binary, work, src, chain + ["cabSecOn=0"])[:, 0]
        off = render(binary, work, src, chain)
        variants, temps = {"off": off, "today 60 %": render(binary, work, src, chain + ["cabDynamics=60"])}, {}
        for label, watts, rs in (("heat 30 W", 30, 8), ("heat 60 W, no NFB", 60, 30), ("heat 400 W, exaggerated", 400, 8)):
            variants[label], t = run(head, off, scale_for(head, watts, rs), rs, Coil(**NOMINAL))
            temps[label] = t[-1]
        target = loudness(off)
        matched = {k: v * 10 ** ((target - loudness(v)) / 20) for k, v in variants.items()}
        trim = min(1.0, 0.98 / max(np.abs(v).max() for v in matched.values()))
        names = list(matched)
        rng.shuffle(names)
        folder = out / f"set{number}_{name}_amp{amp}"
        folder.mkdir(exist_ok=True)
        for letter, variant in zip("ABCDE", names):
            wavfile.write(folder / f"{letter}.wav", RATE, (matched[variant] * trim).astype(np.float32))
            key.append(f"{folder.name};{letter}.wav;{variant}")
        for variant, v in variants.items():
            if variant == "off":
                continue
            steps = [loudness(v[i:i + 3 * RATE]) - loudness(off[i:i + 3 * RATE])
                     for i in range(0, len(off) - 3 * RATE + 1, RATE) if loudness(off[i:i + 3 * RATE]) > target - 15]
            print(f"| {folder.name} | {variant} | {temps.get(variant, float('nan')):.0f} | {loudness(v) - target:+.2f} | "
                  f"{db(rms(matched[variant] - matched['off']) / rms(matched['off'])):.1f} | "
                  f"{min(steps):+.2f} … {max(steps):+.2f} |")
    (out / "key.csv").write_text("\n".join(key) + "\n")


def engl(refs):
    """Does the gain of the loud Engl recording against the silent one fall with time, at equal input level?"""
    a, b = (wavfile.read(refs / f"engl_{n}.wav")[1].astype(float) for n in ("Silent", "Loud"))
    size = 4410
    n = min(len(a), len(b)) // size
    win = np.hanning(size)
    sa, sb = (np.abs(np.fft.rfft(x[:n * size].reshape(n, size) * win, axis=1)) ** 2 for x in (a, b))
    f = np.fft.rfftfreq(size, 1 / 44100)
    for lo, hi in ((40, 10000), (60, 200), (200, 800), (800, 2000), (2000, 5000), (5000, 10000)):
        band = (f >= lo) & (f < hi)
        ea, eb = (10 * np.log10(s[:, band].sum(1) + 1e-20) for s in (sa, sb))
        keep = ea > ea.max() - 30
        t = np.arange(n)[keep] * size / 44100
        m = np.c_[np.ones(keep.sum()), ea[keep], ea[keep] ** 2, t]
        d = eb[keep] - ea[keep]
        c = np.linalg.lstsq(m, d, rcond=None)[0]
        res = d - m @ c
        se = np.sqrt(res @ res / (len(d) - 4) * np.linalg.inv(m.T @ m)[3, 3])
        adj = d - m[:, :3] @ c[:3]
        adj -= adj.mean()
        parts = " ".join(f"{adj[(t >= x) & (t < x + 2.84)].mean():+.1f}" for x in np.arange(4) * 2.84)
        print(f"{lo}-{hi} Hz, {keep.sum()} blocks: {c[3] * 10:+.2f} dB per 10 s (standard error {se * 10:.2f}), by quarters {parts}")


if __name__ == "__main__":
    mode, args = sys.argv[1], [pathlib.Path(p) for p in sys.argv[2:]]
    if mode in ("series", "pairs"):
        args[1 if mode == "series" else 2].mkdir(parents=True, exist_ok=True)
    {"tables": tables, "series": series, "pairs": pairs, "engl": engl}[mode](*args)
