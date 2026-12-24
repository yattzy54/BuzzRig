"""Run from the repository root with Python 3 and a Release buzzrig_render."""
from array import array
import csv
from hashlib import sha256
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

BANDS = [(170, 0.6, 8), (1300, 2, -10), (5300, 4, 7)]
IDS = [f"preEq{i}{k}" for i in range(1, 4) for k in ("Freq", "Q", "Gain")]


def wav(rate, raw):
    return struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", len(raw)+36, b"WAVE",
                       b"fmt ", 16, 3, 2, rate, rate*8, 8, 32, b"data", len(raw)) + raw


def samples(data, rate):
    pos = 12
    fmt = None
    while pos + 8 <= len(data):
        tag, size = struct.unpack_from("<4sI", data, pos)
        pos += 8
        if tag == b"fmt ":
            fmt = struct.unpack_from("<HHIIHH", data, pos)
        if tag == b"data" and fmt == (3, 2, rate, rate*8, 8, 32):
            return data[pos:pos+size]
        pos += size + (size & 1)
    raise ValueError("Expected stereo float WAV")


def delta(a, b, skip=0):
    if len(a) != len(b):
        raise ValueError("Length mismatch")
    return max(abs(x-y) for x, y in zip(array("f", a)[skip:], array("f", b)[skip:]))


def check(ok, label):
    if not ok:
        raise RuntimeError(label)


def run(renderer, core, folder, rate, block, connected):
    src, dst = folder/"in.wav", folder/"out.wav"
    # Unequal stereo channels, enough silence for parameter smoothing to settle.
    signal = array("f", [0.0]) * (2 * (rate//3))
    for n in range(rate//4 + 17):
        for ch in range(2):
            signal.append(sum(0.013 * math.sin(2*math.pi*(f+ch*11)*n/rate) for f, _, _ in BANDS))
    raw = signal.tobytes()
    print(rate, block, "input", sha256(wav(rate, raw)).hexdigest())

    def render(data, **options):
        src.write_bytes(wav(rate, data))
        cmd = [renderer, "--in", src, "--out", dst, "--all-off", "--compensate-latency", "--block", str(block)]
        for k, v in dict({"stereoIn": 1, "preFxSecOn": 1}, **options).items():
            cmd.extend(["--set", f"{k}={v}"])
        subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
        result = samples(dst.read_bytes(), rate)
        check(len(data) == len(result) and all(math.isfinite(x) for x in array("f", result)), "bad output")
        return result

    def params(mask):
        return [v for i, (f, q, g) in enumerate(BANDS) for v in (f, q, g if mask & (1 << i) else 0)]

    def oracle(data, mask):
        return subprocess.check_output([core, str(rate), *map(str, params(mask))], input=data)

    dry = render(raw)
    check(dry == raw, "additional processing before reference Amp")
    check(oracle(dry, 0) == dry, "flat core")
    chorus = render(raw, chrOn=1, chrRate=4, chrMix=9, chrDepth=9)
    amp = {"ampSecOn": 1, "ampChannel": 0, "ampOutput": -12}
    combined = render(raw, chrOn=1, chrRate=4, chrMix=9, chrDepth=9, **amp)
    check(combined == render(chorus, **amp), "two-pass route mismatch")
    expected = render(oracle(chorus, 7), **amp)
    wrong = render(oracle(raw, 7), chrOn=1, chrRate=4, chrMix=9, chrDepth=9, **amp)
    first = delta(expected, wrong)
    last = delta(expected, oracle(combined, 7))
    print("order deltas vs before Chorus / after Amp", first, last)
    check(min(first, last) > 0.002, "route not discriminating")
    for mask in [1, 2, 4, 7]:
        ref = oracle(dry, mask)
        check(delta(ref, dry) > 1e-4, f"silent band mask {mask}")
        if connected:
            result = render(raw, preEqOn=1, **dict(zip(IDS, params(mask))))
            error = delta(result, ref, int(rate*0.3)*2)
            print("mask", mask, "error", error)
            check(error <= 2e-5, f"band mask {mask}")
    if connected:
        settings = dict(zip(IDS, params(7)))
        check(render(raw, preEqOn=0, **settings) == dry, "disabled")
        # 10-eq-bypass (R55): a new project keeps the Pre-EQ when MOD or the pair is off; it was silent before
        for off in ("preFxSecOn", "secModOn"):
            check(render(raw, preEqOn=1, **{off: 0}, **settings) == render(raw, preEqOn=1, **settings), f"{off} off")
        pedals = dict(odOn=1, drtOn=1, phsrOn=1, chrOn=1, chrRate=4, chrMix=9, chrDepth=9)
        check(render(raw, preEqOn=1, **pedals) == render(raw, **pedals), "flat with pedals")
        result = render(raw, preEqOn=1, chrOn=1, chrRate=4, chrMix=9, chrDepth=9, **amp, **settings)
        error = delta(result, expected, int(rate*0.3)*2)
        print("route error", error)
        check(error <= 1e-3, "Chorus -> Pre-EQ -> Amp")


def main(renderer):
    print("renderer", sha256(renderer.read_bytes()).hexdigest())
    rows = subprocess.check_output([renderer, "--print-params"], text=True).splitlines()
    table = {row["id"]: row for row in csv.DictReader(rows, delimiter="\t")}
    missing = sorted(set(IDS + ["preEqOn"]) - table.keys())
    if missing:
        print("MISSING", *missing)
    else:
        check(float(table["preEqOn"]["default"]) == 0, "default on")
        for i, freq in enumerate((200, 1500, 4500), 1):
            for name, spec in [("Freq", (40, 16000, freq)), ("Q", (0.3, 8, 1)), ("Gain", (-12, 12, 0))]:
                row = table[f"preEq{i}{name}"]
                for key, value in zip(("min", "max", "default"), spec):
                    check(math.isclose(float(row[key]), value, abs_tol=1e-4), row)
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        core = folder/"core"
        subprocess.run(["clang++", "-std=c++20", "-O2", "-Isrc", Path(__file__).with_name("core.cpp"),
                        "-o", core], check=True)
        for rate in [44100, 48000, 96000]:
            for block in [64, 512]:
                run(renderer, core, folder, rate, block, not missing)
    if missing:
        sys.exit("Reference verified. Integration untested: parameters missing.")
    print("PASS")


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve())
