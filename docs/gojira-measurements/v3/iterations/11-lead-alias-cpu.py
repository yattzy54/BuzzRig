"""11-lead-alias: load of the built-in amps, engine alone (11-amp-voices-cpu.cpp), base 7a1ce6a against this tree.

python3 11-lead-alias-cpu.py BUILD WORK [run]
BUILD  a configured Ninja build of this tree with the target buzzrig_nam_probe built
WORK   a scratch directory. Without `run` the two binaries are only built; with it, measure on an idle machine.
"""
from pathlib import Path
import shlex, subprocess, sys

here = Path(__file__).resolve().parent
root = here.parents[3]
build, work = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
work.mkdir(parents=True, exist_ok=True)
if len(sys.argv) > 3:
    for name in ('base', 'new', 'new', 'base', 'base', 'new', 'new', 'base'):
        print(name, subprocess.run([work / name], check=True, capture_output=True, text=True).stdout, sep='\n', flush=True)
    sys.exit()
commands = subprocess.run(['ninja', '-C', build, '-t', 'commands', 'buzzrig_nam_probe'], check=True, capture_output=True, text=True).stdout.splitlines()
compile_line = next(s for s in commands if s.endswith('tests/buzzrig_nam_probe.cpp'))
link_line = next(s for s in commands if '-o buzzrig_nam_probe ' in s)


def compile_to(source, obj, include):
    args = shlex.split(compile_line)
    for flag in ('-MF', '-MT', '-o', '-c'):
        i = args.index(flag)
        del args[i:i + 2]
    args.remove('-MD')
    subprocess.run([*args, '-iquote', include, '-c', source, '-o', obj], check=True, cwd=build)


for name in ('base', 'new'):
    src = work / f'src-{name}'
    src.mkdir(exist_ok=True)
    for f in ('NamAmpEngine.h', 'NamAmpEngine.cpp'):
        path = f'src/buzzrig/dsp/{f}'
        text = subprocess.run(['git', 'show', f'7a1ce6a:{path}'], check=True, capture_output=True, cwd=root).stdout if name == 'base' else (root / path).read_bytes()
        (src / f).write_bytes(text)
    compile_to(src / 'NamAmpEngine.cpp', work / f'engine-{name}.o', src)
    (src / 'bench.cpp').write_bytes((here / '11-amp-voices-cpu.cpp').read_bytes())
    compile_to(src / 'bench.cpp', work / f'bench-{name}.o', src)
    line = link_line.replace('CMakeFiles/buzzrig_nam_probe.dir/tests/buzzrig_nam_probe.cpp.o', shlex.quote(str(work / f'bench-{name}.o')))
    line = line.replace('-o buzzrig_nam_probe ', f'-o {shlex.quote(str(work / name))} ')
    line = line.replace('CMakeFiles/buzzrig_nam_probe.dir/src/buzzrig/dsp/NamAmpEngine.cpp.o', shlex.quote(str(work / f'engine-{name}.o')))
    subprocess.run(line, shell=True, check=True, cwd=build)
