"""From repo root: python3 docs/gojira-measurements/v3/iterations/04-chug-96k-parity.py [DI.wav]"""
import hashlib
from pathlib import Path
import subprocess as sp
import sys
import tempfile

base = "4a9392ef5b9013a19f1e627ccd9d881333f00186"
di = Path(sys.argv[1] if len(sys.argv) > 1 else "docs/archive/v2/ab-verification/work/in/DI_A01.wav")
print(di, hashlib.sha256(di.read_bytes()).hexdigest())
with tempfile.TemporaryDirectory() as tmp:
    ref = Path(tmp) / "src"
    for name in ("dsp/SplicePitchEngine.h", "dsp/SplicePitchEngine.cpp", "buzzrig/dsp/ChugSubVoice.h"):
        (ref / name).parent.mkdir(parents=True, exist_ok=True)
        (ref / name).write_bytes(sp.check_output(["git", "show", f"{base}:src/{name}"]))
    binaries = [Path(tmp) / name for name in ("base", "candidate")]
    for exe, src in zip(binaries, (ref, Path("src"))):
        sp.run(["clang++", "-std=c++20", "-O3", "-I", src, Path(__file__).with_suffix(".cpp"),
                src / "dsp/SplicePitchEngine.cpp", "-o", exe], check=True)

    for rate in ("48000", "96000"):
        data = sp.check_output(["ffmpeg", "-v", "error", "-i", di, "-ar", rate, "-ac", "2", "-f", "f32le", "-"])
        for case in ("sub", "-12", "-5", "+7", "+12", "pedal"):
            a, b = [sp.check_output([exe, rate, case], input=data) for exe in binaries]
            if len(a) != len(data) or a != b:
                sys.exit(f"FAIL {rate} {case}")
            print(rate, case, len(data) // 8, hashlib.sha256(a).hexdigest(), "PASS")
