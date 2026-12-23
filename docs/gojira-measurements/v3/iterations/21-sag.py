"""21-sag: build and run the bench 21-sag.cpp. No NumPy, no plugin targets, nothing is written into the repository.

python3 21-sag.py WORK [ARCHIVE_V2] [NAM_DIR]
WORK        a new directory for the scratch copy of NamAmpEngine.cpp, binaries and TSV
ARCHIVE_V2  docs/archive/v2 of the main checkout (local S3.wav, recordings of the reference amp, DI), read only
NAM_DIR     folder with .nam files, read only
Before that, once from the repository root:
  cmake -S . -B build-main -G Ninja -DCMAKE_BUILD_TYPE=Release
  cmake --build build-main --target buzzrig_nam_probe -j2
"""
import hashlib
from pathlib import Path
import shlex
import subprocess
import sys

here = Path(__file__).resolve().parent
root = here.parents[3]
build = root / 'build-main'
engine = root / 'src/buzzrig/dsp/NamAmpEngine.cpp'
work = Path(sys.argv[1]).resolve()
work.mkdir(parents=True)

commands = subprocess.run(['ninja', '-C', build, '-t', 'commands', 'buzzrig_nam_probe'],
                          check=True, capture_output=True, text=True).stdout.splitlines()
compile_line = next(s for s in commands if s.endswith('tests/buzzrig_nam_probe.cpp'))
link_line = next(s for s in commands if '-o buzzrig_nam_probe ' in s)


def compile_to(source, obj, *extra):
    args = shlex.split(compile_line)
    for flag in ('-MF', '-MT', '-o', '-c'):
        i = args.index(flag)
        del args[i:i + 2]
    args.remove('-MD')
    subprocess.run([*args, *extra, f'-I{engine.parent}', '-c', source, '-o', obj], check=True, cwd=build)


def link(binary, bench, engine_object=None):
    line = link_line.replace('CMakeFiles/buzzrig_nam_probe.dir/tests/buzzrig_nam_probe.cpp.o', shlex.quote(str(bench)))
    line = line.replace('-o buzzrig_nam_probe ', f'-o {shlex.quote(str(binary))} ')
    if engine_object:
        line = line.replace('CMakeFiles/buzzrig_nam_probe.dir/src/buzzrig/dsp/NamAmpEngine.cpp.o', shlex.quote(str(engine_object)))
    subprocess.run(line, shell=True, check=True, cwd=build)


# The scratch copy: depth and speed become variables, the envelope is logged. Each text must occur exactly once.
text = engine.read_text()
for old, new in [
        ('const float sagComp = 1.0f / (1.0f + 0.35f * sagEnv);',
         'const float sagComp = 1.0f / (1.0f + sag21::k * sagEnv);\n'
         '    if constexpr (!Settle) if (sag21::log != nullptr) *sag21::log++ = sagEnv;'),
        ('(ax > sagEnv ? 0.004f : 0.0003f)', '(ax > sagEnv ? sag21::up : sag21::down)'),
        ('namespace buzzrig {\n', 'namespace sag21 { extern float k, up, down; extern float* log; }\nnamespace buzzrig {\n')]:
    if text.count(old) != 1:
        sys.exit(f'NamAmpEngine.cpp has changed, not found once: {old}')
    text = text.replace(old, new)
(work / 'NamAmpEngine.cpp').write_text(text)

compile_to(engine, work / 'engine_base.o')  # not the object in build-main: it may be stale
compile_to(work / 'NamAmpEngine.cpp', work / 'engine_probe.o')
compile_to(here / '21-sag.cpp', work / 'bench_base.o')
compile_to(here / '21-sag.cpp', work / 'bench_probe.o', '-DSAG_PROBE')
link(work / 'base', work / 'bench_base.o', work / 'engine_base.o')
link(work / 'probe', work / 'bench_probe.o', work / 'engine_probe.o')


def run(name, *args, binary='probe', save=None):
    out = subprocess.run([work / binary, name, *map(str, args)], check=True, capture_output=True, text=True).stdout
    with (work / f'{save or name}.tsv').open('a') as f:
        f.write(out)
    return out


print('NamAmpEngine.cpp', hashlib.sha256(engine.read_bytes()).hexdigest())
base, probe = run('hash', binary='base', save='hash-base'), run('hash')
lines = base.splitlines()
repeats = all(len(set(lines[i:i + 3])) == 1 for i in range(0, len(lines), 3))
print(f'{len(lines)} renders, probe == base: {base == probe}, three repeats equal: {repeats}')
if base != probe or not repeats:
    sys.exit(1)
for rate in (44100, 48000, 96000):
    for burst in (-36, -24, -12, -6):
        path = work / f'input_{rate}_{burst}.f32'
        run('input', rate, burst, path)
        print('input', rate, burst, hashlib.sha256(path.read_bytes()).hexdigest())
run('grid')

if len(sys.argv) > 2:
    archive = Path(sys.argv[2])
    s3 = archive / 'inputs/synthetic/S3.wav'
    print('S3.wav', hashlib.sha256(s3.read_bytes()).hexdigest())
    run('s3', s3)
    for channel, name in enumerate(('CLEAN', 'RUST', 'HOT')):
        for gain in ('0.25', '0.5', '1'):
            wav = archive / f'runs/2026-12-19-v2/raw/reference/amp_{channel}_gain_{gain}.wav'
            print(wav.name, hashlib.sha256(wav.read_bytes()).hexdigest())
            run('ref', f'{name} ref G{gain}', wav)
    di = [archive / f'ab-verification/work/in/DI_{n}.wav' for n in ('A01', 'A04', 'B01')]
    for wav in di:
        print(wav.name, hashlib.sha256(wav.read_bytes()).hexdigest())
    run('di', *di)
if len(sys.argv) > 3:
    for model in ('MEZZABARBA MZERO/MZERO-CLEAN', 'Victory V40 Deluxe 2020/Victory_V40_Deluxe_Low_Gain_DI_V2',
                  'EVH 5150iii Ivory FULL Pack/APP-5153-Ivory-Green-V', 'EVH 5150iii Ivory FULL Pack/APP-5153-Ivory-Red-V',
                  'MESA DUAL RECTIFIER 2025/2. MESA DUAL RECTIFIER 2025 _ RHYTHM #2'):
        path = Path(sys.argv[3]) / f'{model}.nam'
        print(path.name, hashlib.sha256(path.read_bytes()).hexdigest())
        run('nam', path)
