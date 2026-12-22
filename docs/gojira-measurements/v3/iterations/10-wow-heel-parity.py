"""10-wow-heel: what must not change, base engine against the candidate, all samples compared. From the repo root:

    python3 docs/gojira-measurements/v3/iterations/10-wow-heel-parity.py DI.wav [BASE_COMMIT]      (needs ffmpeg, clang++)

Static shifts and Chug Sub: every byte equal. `pedal` (0..+12..0 st, 150 ms) returns to unison only for an instant at the bottom of the
triangle, so it checks that a moving pedal never reaches the new branch. Harness: 04-chug-96k-parity.cpp.
"""
import hashlib, pathlib, subprocess as sp, sys, tempfile

here = pathlib.Path(__file__).resolve().parent
di, base = sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else '7e7dccf'
print('DI SHA-256', hashlib.sha256(open(di, 'rb').read()).hexdigest(), 'base', base)
bad = 0
with tempfile.TemporaryDirectory() as tmp:
    ref = pathlib.Path(tmp) / 'src'
    for name in ('dsp/SplicePitchEngine.h', 'dsp/SplicePitchEngine.cpp', 'buzzrig/dsp/ChugSubVoice.h'):
        (ref / name).parent.mkdir(parents=True, exist_ok=True)
        (ref / name).write_bytes(sp.check_output(['git', 'show', f'{base}:src/{name}']))
    exe = [f'{tmp}/base', f'{tmp}/cand']
    for e, src in zip(exe, (ref, pathlib.Path('src'))):
        sp.run(['clang++', '-std=c++20', '-O3', '-I', src, here / '04-chug-96k-parity.cpp', src / 'dsp/SplicePitchEngine.cpp', '-o', e], check=True)
    for rate in ('44100', '48000', '96000'):
        data = sp.check_output(['ffmpeg', '-v', 'error', '-i', di, '-ar', rate, '-ac', '2', '-f', 'f32le', '-'])
        for case in ('sub', '-24', '-12', '-5', '0', '7', '12', '24', 'pedal'):
            a, b = [sp.run([e, rate, case], input=data, stdout=sp.PIPE, check=True).stdout for e in exe]
            ok = len(a) == len(data) and a == b
            bad += not ok
            print(rate, case, len(data) // 8, hashlib.sha256(a).hexdigest()[:16], 'PASS' if ok else 'FAIL')
sys.exit(bad > 0)
