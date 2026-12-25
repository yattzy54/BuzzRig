# DEPRECATED (24-legacy-remove, R96): historical script referencing removed driveLayout/driveSel parameters.
"""From repo root: python3 .../16-sanitizers.py BUILD DI_A01.wav NEW_RESULTS.
Requires a Ninja build of buzzrig_render and buzzrig_tests. Keeps all failures.
"""
import os
from pathlib import Path
import shlex
import subprocess
import sys

build, di, out = map(lambda arg: Path(arg).resolve(), sys.argv[1:])
out.mkdir()
(out / 'Library/Caches').mkdir(parents=True)
env = dict(os.environ, HOME=str(out), CFFIXED_USER_HOME=str(out),
           TMPDIR=str(out)+'/', UBSAN_OPTIONS='print_stacktrace=1',
           TSAN_OPTIONS='halt_on_error=0')
commands = subprocess.check_output(['ninja', '-t', 'commands', 'buzzrig_render'],
                                   cwd=build, text=True).splitlines()
compile_args = shlex.split(next(cmd for cmd in commands if cmd.endswith('/tests/buzzrig_render.cpp')))
link = shlex.split(commands[-1])[2:-2]
obj = out / 'stress.o'
stress = out / 'stress'
source = Path(__file__).resolve().with_name('16-sanitizers-stress.cpp')
subprocess.run(compile_args[:compile_args.index('-MD')] + ['-c', source, '-o', obj],
               check=True, cwd=build, env=env)
link[link.index('CMakeFiles/buzzrig_render.dir/tests/buzzrig_render.cpp.o')] = obj
link[link.index('-o')+1] = stress
subprocess.run(link, check=True, cwd=build, env=env)

failed = []
def run(name, args):
    log = out / (name + '.log')
    with log.open('w') as stream:
        result = subprocess.run(args, cwd=out, env=env, stdout=stream, stderr=subprocess.STDOUT)
    content = log.read_text(errors='replace')
    bad = result.returncode or any(s in content for s in (
        'runtime error:', 'ERROR: AddressSanitizer', 'WARNING: ThreadSanitizer'))
    if name.startswith('render'):
        bad |= any(s not in content.splitlines() for s in
                   ('alloc_check_probe_active\t1', 'alloc_check_new_calls\t0'))
    print(name, result.returncode, 'FAIL' if bad else 'PASS', flush=True)
    if bad:
        failed.append(name)

run('markers', [stress, 'markers'])
run('concurrent', [stress])
for program, block in [(0, 64), (1, 512)]:
    name = f'render-{program}'
    run(name, [build / 'buzzrig_render', '--in', di, '--out', out / (name+'.wav'),
               '--program', str(program), '--block', str(block), '--prepare-block', '64',
               '--alloc-check', '--state-check', '--sr-check',
               '--automate', 'inputGain=-6:3', '--automate', 'hm2Drive=0:100',
               *[arg for assignment in ('compOn=1 tgOn=1 wowOn=1 octOn=1 oct1=40 oct2=20 '
                                        'subLevel=50 driveLayout=1 hm2On=1 dlyOn=1 revOn=1 '
                                        'shimmerOn=1 radio_bypass=0 limOn=1').split()
                 for arg in ('--set', assignment)]])
sys.exit(bool(failed))
