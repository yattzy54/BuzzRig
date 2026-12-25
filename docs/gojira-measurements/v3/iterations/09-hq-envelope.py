#!/usr/bin/env python3
"""09-hq-envelope: Formant 0/35/65 and an offline wide-envelope correction (W) of HQ Transpose.

usage (from the repository root, build-wt already holds polypitch_dsp, buzzrig_render and transpose_m4_test):
  python3 -I docs/gojira-measurements/v3/iterations/09-hq-envelope.py BUILD WORK DI_DIR measure
  python3 -I docs/gojira-measurements/v3/iterations/09-hq-envelope.py BUILD WORK DI_DIR pairs OUT_DIR [seed]
OUT_DIR must not exist. Audio stays out of Git. Needs clang++ and ffmpeg."""
import array, csv, hashlib, math, os, random, re, statistics, subprocess, sys, wave
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
build, work, di_dir = (Path(a).resolve() for a in sys.argv[1:4])
SR = 48000
HELD = ('A03', 'A06', 'B02')
ALL = ('A01', 'A02', 'A03', 'A04', 'A06', 'B01', 'B02')
VAR = {'F0': (0.0, 0), 'F35': (0.35, 0), 'F65': (0.65, 0), 'W': (0.0, 1)}
TONES = {'clean': ('0', '4'), 'drive': ('2', '7')}   # built-in amp: CLEAN Gain 4, LEAD Gain 7
work.mkdir(parents=True, exist_ok=True)
sha = lambda p: hashlib.sha256(Path(p).read_bytes()).hexdigest()


def run(*cmd, **kw):
    return subprocess.run([str(c) for c in cmd], check=True, capture_output=True, **kw).stdout


def compile_(src, out, extra=()):
    lib = next(build.rglob('libpolypitch_dsp.a'))
    run('clang++', '-std=c++20', '-O2', '-I', ROOT / 'src', '-I', ROOT / 'tests', '-I', HERE, *extra, src, lib,
        '-framework', 'Accelerate', '-o', out)


tool = work / 'envtool'
compile_(HERE / '09-hq-envelope.cpp', tool)


def load(p):
    a = array.array('f'); a.frombytes(Path(p).read_bytes()); return a


def save(p, x):
    Path(p).write_bytes(array.array('f', x).tobytes())


def di(name):
    p = work / f'DI_{name}.f32'
    if not p.exists():
        run('ffmpeg', '-v', 'error', '-i', di_dir / f'DI_{name}.wav', '-af', 'pan=mono|c0=c0', '-ar', SR, '-f', 'f32le', p)
    return p


def shifted(name, st, v):
    p = work / f'{name}_{st:+d}_{v}.f32'
    run(tool, 'render', di(name), p, SR, st, *VAR[v])
    return p


# ------------------------------------------------------------------------------------------------------------ measure
def m4_bench():
    """transpose_m4_test with the W correction added behind an environment variable."""
    text = (ROOT / 'tests/transpose_m4_test.cpp').read_text()
    mark = '        return y;\n    }\n    return x;'
    assert text.count(mark) == 1, 'transpose_m4_test.cpp changed: update the insertion point'
    text = text.replace(mark, '        if (std::getenv("ENV_W")) envw::apply(x, y, engine.getLatencySamples(), sr);\n' + mark)
    text = text.replace('#include "transpose_m4.h"', '#include "transpose_m4.h"\n#include "09-hq-envelope.h"')
    src = work / 'm4_w.cpp'
    src.write_text(text)
    flags = subprocess.check_output(['ninja', '-C', str(build), '-t', 'commands', 'transpose_m4_test'], text=True)
    compile_line = next(l for l in flags.splitlines() if 'transpose_m4_test.cpp' in l and ' -c ' in l)
    link_line = [l for l in flags.splitlines() if ' -o transpose_m4_test ' in l][-1]
    obj = work / 'm4_w.o'
    compile_line = re.sub(r' -MD -MT \S+ -MF \S+', '', compile_line)
    compile_line = re.sub(r' -o \S+ -c \S+', f' -I{HERE} -I{ROOT / "tests"} -o {obj} -c {src}', compile_line)
    subprocess.run(compile_line, shell=True, check=True, cwd=build)
    link_line = link_line.split('&& ', 1)[-1].split(' && :')[0]
    link_line = re.sub(r'\S*transpose_m4_test\.cpp\.o', str(obj), link_line)
    link_line = link_line.replace(' -o transpose_m4_test ', f' -o {work / "m4_w"} ')
    subprocess.run(link_line, shell=True, check=True, cwd=build)
    return work / 'm4_w'


def m4_summary(path):
    rows = list(csv.DictReader(open(path)))
    out = {}
    for r in rows:
        out.setdefault((r['suite'], int(r['shift_st']), int(r['sample_rate_hz'])), []).append(r)
    res = {}
    for k, rs in out.items():
        err = sorted(abs(float(r['err_cents'])) for r in rs if r['lost'] == '0')
        tgt = [float(r['target_db']) for r in rs]
        res[k] = dict(lines=len(rs), lost=sum(r['lost'] == '1' for r in rs),
                      err_med=statistics.median(err), err_p95=err[round(.95 * (len(err) - 1))],
                      over3=sum(e > 3 for e in err), tgt_min=min(tgt), tgt_low=sum(t < -3 for t in tgt),
                      upper_low=sum(float(r['target_db']) < -3 for r in rs if r['component'] == '2'))
    return res


def measure():
    print('## sources')
    for n in ALL:
        print(sha(di_dir / f'DI_{n}.wav'), f'DI_{n}')
    print('## synth (source-filter, 500-6000 Hz)')
    print(run(tool, 'synth', text=True))
    bench = m4_bench()
    held = [di_dir / f'DI_{n}.wav' for n in HELD]
    summary = []
    for v, (formant, wide) in VAR.items():
        env = dict(os.environ, **({'ENV_W': '1'} if wide else {}))
        res = {}
        for tag, args in (('synth', ['--suite', 'a,b,phase,weak', '--sr', '44100,48000,96000']),
                          ('other', ['--suite', 'fifth,bend']), ('di', ['--suite', 'di', *held])):
            out = work / f'm4_{v}_{tag}.csv'
            run(bench, *args, '--engine', 'hq', '--shift', '7,-5', '--formant', formant, '--csv', out, env=env)
            res.update(m4_summary(out))
        summary += [dict(variant=v, suite=s, shift=st, sr=sr, **d) for (s, st, sr), d in res.items()]
    with open(work / 'm4_summary.csv', 'w', newline='') as f:
        w = csv.DictWriter(f, fieldnames=list(summary[0])); w.writeheader(); w.writerows(summary)
    print('## M4 totals (all suites, rates and shifts)')
    for v in VAR:
        rs = [r for r in summary if r['variant'] == v]
        for name, sel in (('synthetic', [r for r in rs if r['suite'] != 'di']), ('held-out DI', [r for r in rs if r['suite'] == 'di'])):
            print(v, name, 'lines', sum(r['lines'] for r in sel), 'lost', sum(r['lost'] for r in sel),
                  '>3ct', sum(r['over3'] for r in sel), 'tgt<-3', sum(r['tgt_low'] for r in sel),
                  'upper(a,b)<-3', sum(r['upper_low'] for r in sel if r['suite'] in 'ab'),
                  'worst p95', round(max(r['err_p95'] for r in sel), 2))
    print('## LTAS 500-8000 Hz against the input, dB: rms difference / 2.5-8 kHz tilt')
    for st in (7, -5):
        for v in VAR:
            vals = []
            for n in ALL:
                vals.append([float(t) for t in run(tool, 'ltas', di(n), shifted(n, st, v), SR, text=True).split()])
            print(f'{st:+d} {v}: rms median {statistics.median(a for a, _ in vals):.2f} max {max(a for a, _ in vals):.2f};'
                  f' tilt median {statistics.median(b for _, b in vals):+.2f} range {min(b for _, b in vals):+.2f}..{max(b for _, b in vals):+.2f}')


# -------------------------------------------------------------------------------------------------------------- pairs
def excerpt_start(x, seconds=8):
    """First whole second of the loudest 8 s window (chosen from the input only)."""
    e = [sum(v * v for v in x[i * SR:(i + 1) * SR]) for i in range(len(x) // SR)]
    return max(range(len(e) - seconds), key=lambda i: sum(e[i:i + seconds]))


def amp(src, tone):
    """Whole file through one built-in amp and cab; returns mono (left+right)/2."""
    wav, out = work / 'amp_in.wav', work / 'amp_out.wav'
    run('ffmpeg', '-v', 'error', '-y', '-f', 'f32le', '-ar', SR, '-ac', 1, '-i', src, '-ac', 2, '-af',
        'pan=stereo|c0=c0|c1=c0', '-c:a', 'pcm_f32le', wav)
    home = work / 'home'; home.mkdir(exist_ok=True)
    ch, gain = TONES[tone]
    run(build / 'buzzrig_render', '--in', wav, '--out', out, '--all-off', '--set', 'ampSecOn=1', '--set', 'cabSecOn=1',
        '--set', f'ampChannel={ch}', '--set', f'ampGain={gain}', '--compensate-latency', '--tail-sec', '0.2',
        env=dict(os.environ, HOME=str(home), CFFIXED_USER_HOME=str(home)))
    raw = work / 'amp_out.f32'
    run('ffmpeg', '-v', 'error', '-y', '-i', out, '-af', 'pan=mono|c0=0.5*c0+0.5*c1', '-ar', SR, '-f', 'f32le', raw)
    return load(raw)


def lufs(x):
    p = work / 'lufs.f32'; save(p, x)
    r = subprocess.run(['ffmpeg', '-nostats', '-f', 'f32le', '-ar', str(SR), '-ac', '1', '-i', str(p), '-af', 'ebur128',
                        '-f', 'null', '-'], capture_output=True, text=True, check=True).stderr
    return float(re.findall(r'I:\s+(-?[\d.]+) LUFS', r)[-1])


def cut(x, start):
    y = list(x[start * SR:(start + 8) * SR])
    for k in range(480):
        y[k] *= k / 480; y[-1 - k] *= k / 480
    return y


def write(p, x):
    with open(p, 'xb') as f, wave.open(f, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(3); w.setframerate(SR)
        w.writeframes(b''.join(int(round(max(-1, min(1, v)) * 8388607)).to_bytes(3, 'little', signed=True) for v in x))


def pairs(out, seed):
    rng = random.Random(seed)
    out.mkdir(parents=True)
    items = []
    for n in HELD:
        start = excerpt_start(load(di(n)))
        for tone in TONES:
            ref = cut(amp(di(n), tone), start)
            for st in (-5, 7):
                clip = {v: cut(amp(shifted(n, st, v), tone), start) for v in VAR}
                for other in ('F0', 'F65', 'W'):
                    items.append(dict(di=n, start=start, tone=tone, st=st, kind='test', names=['F35', other],
                                      audio={'F35': clip['F35'], other: clip[other]}, ref=ref))
    # hidden controls (v3 README): identical A/B, and repeats of real pairs with a new order
    for it in rng.sample(items, 3):
        items.append(dict(it, kind='identical', names=['F35', 'F35'], audio={'F35': it['audio']['F35']}))
    for it in rng.sample([i for i in items if i['kind'] == 'test'], 4):
        items.append(dict(it, kind='repeat', names=list(it['names'])))
    rng.shuffle(items)
    items.sort(key=lambda i: i['tone'])   # clean session first, then drive; order inside is random
    rows, mismatch = [], 0.0
    for num, it in enumerate(items, 1):
        d = out / f'{num:02d}'; d.mkdir()
        names = list(it['names']); rng.shuffle(names)
        clips = [it['audio'][names[0]], it['audio'][names[1]], it['ref']]
        gains = [10 ** ((-23.0 - lufs(c)) / 20) for c in clips]
        clips = [[v * g for v in c] for g, c in zip(gains, clips)]
        peak = max(max(map(abs, c)) for c in clips)
        scale = min(1.0, 0.891 / peak)
        clips = [[v * scale for v in c] for c in clips]
        lv = [lufs(c) for c in clips]
        mismatch = max(mismatch, max(lv) - min(lv))
        for name, c in zip(('A', 'B', 'REF'), clips):
            write(d / f'{name}.wav', c)
        a, b = work / 'a.f32', work / 'b.f32'
        save(a, clips[0]); save(b, clips[1])
        delta = run(tool, 'ltas', a, b, SR, text=True).split()[0]
        rows.append([f'{num:02d}', it['di'], it['start'], it['tone'], it['st'], it['kind'], *names, delta])
    with open(out / 'key.csv', 'x', newline='') as f:
        csv.writer(f).writerows([['pair', 'di', 'start_s', 'tone', 'shift_st', 'kind', 'A', 'B', 'ltas_AB_rms_db'], *rows])
    with open(out / 'answers.csv', 'x', newline='') as f:
        csv.writer(f).writerows([['pair', 'нравится_больше(A/B/равно)', 'ближе_к_REF_по_тембру(A/B/равно)', 'заметки_и_секунды'],
                                 *[[r[0], '', '', ''] for r in rows]])
    print('pairs', len(rows), 'max loudness mismatch', round(mismatch, 2), 'LU')
    for tone in TONES:
        for st in (-5, 7):
            for other in ('F0', 'F65', 'W'):
                vals = [float(r[8]) for r in rows if r[3] == tone and r[4] == st and r[5] == 'test' and other in r[6:8]]
                print(f'{tone} {st:+d} F35 vs {other}: LTAS rms difference after amp {min(vals):.2f}..{max(vals):.2f} dB')


if sys.argv[4] == 'measure':
    measure()
else:
    pairs(Path(sys.argv[5]).resolve(), int(sys.argv[6]) if len(sys.argv) > 6 else 1225)
