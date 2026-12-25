"""11-cab-capsule: what a mic angle would change. Offline; nothing here is part of the plugin.

python 11-cab-capsule.py angles <ir-dir> <grid-dir>
python 11-cab-capsule.py pairs <buzzrig_render> <ir-dir> <di-dir> <workdir> <listening-dir>

<ir-dir>: 11-cab-capsule-gen.js ... 0.3,0.55 3 sm57,e906,md421,re20,u87,ribbon 0,15,30,45,60
<grid-dir>: the grid of 11-cab-positions (NAME-xPP-dCM.wav), from its commit.
"""
import hashlib, pathlib, random, subprocess, sys, warnings
import numpy as np
from scipy.io import wavfile
from scipy.signal import lfilter

warnings.filterwarnings("ignore", category=wavfile.WavFileWarning)
RATE, NFFT = 48000, 1 << 16
MICS = ["SM57", "e906", "MD421", "RE20", "U87", "RIBB"]
GRID = 80 * 2 ** (np.arange(int(6 * np.log2(100)) + 1) / 6)  # 80 Hz - 8 kHz, sixth octaves


def read(path):
    rate, x = wavfile.read(path)
    x = x.astype(np.float64) / (np.iinfo(x.dtype).max if x.dtype.kind == "i" else 1.0)
    return rate, x


def response(path, centres=GRID, width=1 / 6):
    rate, x = read(path)
    power = np.abs(np.fft.rfft(x, NFFT)) ** 2
    f = np.fft.rfftfreq(NFFT, 1 / rate)
    return np.array([10 * np.log10(power[(f >= c * 2 ** (-width / 2)) & (f < c * 2 ** (width / 2))].mean()) for c in centres])


def shape(d):
    return np.sqrt(np.mean((d - d.mean()) ** 2)), np.abs(d - d.mean()).max()


def angles(irs, grid):
    bands = [125, 250, 500, 1000, 2000, 4000, 8000]
    print("Computed IRs, 3 cm, x = 0.3 of the radius: change against 0 degrees, third octaves, dB")
    print("| mic | angle | " + " | ".join(map(str, bands)) + " | shape RMS / peak 80-8k |\n|---|---|" + "---|" * 8)
    for mic in MICS:
        base = irs / f"{mic}-x30-d3-a0.wav"
        for a in (15, 30, 45, 60):
            other = irs / f"{mic}-x30-d3-a{a}.wav"
            row = response(other, bands, 1 / 3) - response(base, bands, 1 / 3)
            rms, peak = shape(response(other) - response(base))
            print(f"| {mic} | {a} | " + " | ".join(f"{v:+.1f}" for v in row) + f" | {rms:.2f} / {peak:.1f} |")

    print("\nCan Position and Distance stand in for the angle? Best IR between the grid nodes (level free), shape RMS dB")
    print("| mic | from x | angle | angle alone | best position/distance | what is left |\n|---|---|---|---|---|---|")
    for mic in MICS:
        nodes = {(x, d): response(grid / f"{mic}-x{x}-d{d}.wav") for x in (0, 30, 55, 80) for d in (1, 3, 6, 12)}
        cands = {}
        for x0, x1 in ((0, 30), (30, 55), (55, 80)):
            for d0, d1 in ((1, 3), (3, 6), (6, 12)):
                for u in np.linspace(0, 1, 11):
                    for v in np.linspace(0, 1, 11):
                        r = (nodes[x0, d0] * (1 - u) + nodes[x1, d0] * u) * (1 - v) + (nodes[x0, d1] * (1 - u) + nodes[x1, d1] * u) * v
                        cands[(x0 + (x1 - x0) * u) / 100, d0 * (d1 / d0) ** v] = r
        for x in (30, 55):
            for a in (30, 60):
                target = response(irs / f"{mic}-x{x}-d3-a{a}.wav")
                alone = shape(target - response(irs / f"{mic}-x{x}-d3-a0.wav"))[0]
                key = min(cands, key=lambda k: shape(target - cands[k])[0])
                print(f"| {mic} | {x / 100:.2f} | {a} | {alone:.2f} | x {key[0]:.2f}, {key[1]:.1f} cm | {shape(target - cands[key])[0]:.2f} |")


def render(binary, work, x, ir):
    src, dst = work / "in.wav", work / "out.wav"
    wavfile.write(src, RATE, np.asarray(x, np.float32))
    subprocess.run([str(binary), "--in", str(src), "--out", str(dst), "--quiet", "--block", "128", "--set", "odOn=0",
                    "--set", "ampChannel=" + str(render.amp), "--set", "cabBOn=0", "--ir", f"A={ir}"], check=True, capture_output=True)
    _, y = read(dst)
    src.unlink()
    dst.unlink()
    return y


def loudness(y):
    """BS.1770 K-weighting at 48 kHz, ungated."""
    y = lfilter([1.53512485958697, -2.69169618940638, 1.19839281085285], [1, -1.69065929318241, 0.73248077421585], y, axis=0)
    y = lfilter([1.0, -2.0, 1.0], [1, -1.99004745483398, 0.99007225036621], y, axis=0)
    return 10 * np.log10(np.sum(np.mean(np.square(y), axis=0)) + 1e-20) - 0.691


def pairs(binary, irs, di, work, out):
    out.mkdir(parents=True, exist_ok=True)
    rng = random.SystemRandom()
    key = ["set;file;variant"]
    rms = lambda v: np.sqrt(np.mean(v * v))
    print("| set | variant | LU before match | after match against 0 degrees, dB |\n|---|---|---|---|")
    for number, (name, amp, mic) in enumerate((("DI_A01", 1, "SM57"), ("DI_B02", 1, "SM57"), ("DI_A01", 0, "SM57"),
                                               ("DI_A01", 1, "RIBB")), 1):
        rate, src = read(di / f"{name}.wav")
        assert rate == RATE
        src = (src if src.ndim == 1 else src[:, 0])[:12 * RATE]
        print(f"<!-- {name} {hashlib.sha256((di / f'{name}.wav').read_bytes()).hexdigest()} -->")
        render.amp = amp
        files = {"0 deg": f"{mic}-x30-d3-a0", "30 deg": f"{mic}-x30-d3-a30", "60 deg": f"{mic}-x30-d3-a60",
                 "Position to 0.55, 0 deg": f"{mic}-x55-d3-a0"}
        variants = {k: render(binary, work, src, irs / f"{v}.wav") for k, v in files.items()}
        target = loudness(variants["0 deg"])
        matched = {k: v * 10 ** ((target - loudness(v)) / 20) for k, v in variants.items()}
        trim = min(1.0, 0.98 / max(np.abs(v).max() for v in matched.values()))
        names = list(matched)
        rng.shuffle(names)
        folder = out / f"set{number}_{name}_amp{amp}_{mic}"
        folder.mkdir(exist_ok=True)
        for letter, variant in zip("ABCD", names):
            wavfile.write(folder / f"{letter}.wav", RATE, (matched[variant] * trim).astype(np.float32))
            key.append(f"{folder.name};{letter}.wav;{variant}")
        for variant in list(variants)[1:]:
            a, b = matched[variant], matched["0 deg"]
            print(f"| {folder.name} | {variant} | {loudness(variants[variant]) - target:+.2f} | "
                  f"{20 * np.log10(rms(a - b) / rms(b)):.1f} |")
    (out / "key.csv").write_text("\n".join(key) + "\n")


if __name__ == "__main__":
    mode, args = sys.argv[1], [pathlib.Path(p) for p in sys.argv[2:]]
    if mode == "pairs":
        args[3].mkdir(parents=True, exist_ok=True)
    {"angles": angles, "pairs": pairs}[mode](*args)
