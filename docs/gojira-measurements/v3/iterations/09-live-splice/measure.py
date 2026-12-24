#!/usr/bin/env python3
"""09-live-splice: attack lag, repeated attacks, echo and head delay, shipped Live against a candidate.

usage: python3 -I measure.py <base_splice_cli> <cand_splice_cli> <new_work_dir> <di.wav ...> [-- cand_key=value ...]

Lags are relative to the input with PDC already removed (splice_cli trims it). Synthetic inputs are generated here.
Needs ffmpeg and docs/archive/regression/regress.py (envelopes, attack delay, repeated-attack and tremolo rules).
"""
import array, math, os, random, statistics, struct, subprocess, sys
from pathlib import Path

args = sys.argv[1:]
extra = []
if '--' in args:
    extra = args[args.index('--') + 1:]
    args = args[:args.index('--')]
base, cand, work, dis = args[0], args[1], Path(args[2]).resolve(), args[3:]
work.mkdir(parents=True)
os.environ['REGRESS_SCRATCH'] = str(work)
sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[4] / 'archive/regression'))
import regress as R  # noqa: E402

SR, PDC, SHIFTS = 48000, 58, [2, -2, -5, -12, 7]
random.seed(1)


def write(path, x):
    d = b''.join(struct.pack('<ff', v, v) for v in x)
    path.write_bytes(b'RIFF' + struct.pack('<I', 36 + len(d)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 3, 2, SR, SR * 8, 8, 32)
                     + b'data' + struct.pack('<I', len(d)) + d)


def samples(path):
    raw = path.read_bytes()
    q = raw.index(b'data') + 8
    return array.array('f', raw[q:q + (len(raw) - q) // 8 * 8])[0::2]


def click(x, i, a):
    for k in range(144):
        x[i + k] += a * (random.random() * 2 - 1) * math.exp(-k / 40)


def two(t, f2):
    return math.sin(2 * math.pi * 82 * t) + math.sin(2 * math.pi * f2 * t)


def synth():
    n = 20 * SR
    pluck = [0.0] * n          # two-note chord picked every 0.6 s
    for j in range(32):
        s, f2 = int((0.3 + 0.6 * j) * SR), [103, 98, 110, 131][j % 4]
        for i in range(s, min(n, s + int(0.55 * SR))):
            t = (i - s) / SR
            pluck[i] = 0.15 * math.exp(-t / 0.4) * min(1, t / 0.002) * min(1, (0.55 - t) / 0.01) * two(t, f2)
        click(pluck, s, 0.2)
    over = [0.1 * (math.sin(2 * math.pi * 82 * i / SR) + math.sin(2 * math.pi * 103 * i / SR + 0.3)) for i in range(n)]
    for j in range(27):        # a third note picked on top of the held pair every 0.7 s
        s = int((0.8 + 0.7 * j) * SR)
        for i in range(s, min(n, s + int(0.3 * SR))):
            t = (i - s) / SR
            over[i] += 0.25 * math.exp(-t / 0.1) * min(1, t / 0.002) * math.sin(2 * math.pi * 294 * t)
        click(over, s, 0.2)
    return {'syn_pluck': pluck, 'syn_overlay': over}


inputs = {}
for name, x in synth().items():
    inputs[name] = work / f'{name}.wav'
    write(inputs[name], x)
inputs['syn_trem'] = work / 'syn_trem.wav'
R.trem_synth(inputs['syn_trem'], 50, 40)
for path in dis:
    name = Path(path).stem.replace(' ', '_')
    inputs[name] = work / f'{name}.wav'
    subprocess.check_call(['ffmpeg', '-v', 'error', '-i', path, '-ar', str(SR), '-af', 'pan=stereo|c0=c0|c1=c0',
                           '-c:a', 'pcm_f32le', '-fflags', '+bitexact', str(inputs[name])])


def pct(v, q):
    v = sorted(v)
    return v[min(len(v) - 1, int(round(q * (len(v) - 1))))] if v else float('nan')


def echo_ms(fi, fo):
    """1 ms frames louder than the input by 6 dB right after the input fell by 12 dB."""
    a, b = fi['bb_db'], fo['bb_db']
    count = 0
    for t in range(60, min(len(a), len(b)) - 5):
        ref = max(a[t - 12:t + 3])
        if ref < max(a[t - 60:t - 12]) - 12 and b[t] > ref + 6 and b[t] > -60:
            count += 1
    return count


total = {}
for name, path in inputs.items():
    fi = R.di_features(path)
    x = samples(path)
    for st in SHIFTS:
        out, row = [], []
        for label, binary, more in (('base', base, []), ('cand', cand, extra)):
            wav, trace = work / f'{name}_{st}_{label}.wav', work / f'{name}_{st}_{label}.trace'
            subprocess.check_output([binary, str(path), str(wav), str(st), 'block=512'] + more,
                                    env=dict(os.environ, SPLICE_TRACE=str(trace)))
            out.append(samples(wav))
            fo = R.di_features(wav)
            key = 'hf_db' if len(R.di_onsets(fi['hf_db'])) >= 3 else 'bb_db'
            lags, repeats, missed = [], 0, 0
            for onset in R.di_onsets(fi[key]):
                lag, _ = R.attack_delay(fi[key], fo[key], onset)
                if lag is None:
                    missed += 1
                    continue
                lags.append(lag)
                own = R.reattacks(fi[key], onset)
                repeats += sum(all(abs(p - q) > 3 for q in own) for p in R.reattacks(fo[key], onset + round(lag)))
            tr = array.array('f', trace.read_bytes())
            head = [(tr[i] - PDC) * 1000 / SR for i in range(0, min(len(tr), len(x)), 48) if abs(x[i]) > 0.003]
            echo = echo_ms(fi, fo)
            text = (f'att {len(lags)} miss {missed} lag p50 {pct(lags, .5):.1f} p95 {pct(lags, .95):.1f} rep {repeats} '
                    f'echo {echo} head p50 {pct(head, .5):.1f} p95 {pct(head, .95):.1f}')
            if name == 'syn_trem':
                t = R.trem_eval(fi, fo, R.trem_syn_runs(50), tail=True)
                text += f" | trem extra {t['extra_pct']:.2f} dropouts {t['dropouts_pct']:.2f} lost {t['lost_pct']:.2f}"
            row.append(text)
            kind = 'syn' if name.startswith('syn') else 'di'
            s = total.setdefault((kind, st, label), [[], [], 0, 0])
            s[0] += lags
            s[1] += head
            s[2] += repeats
            s[3] += echo
        changed = sum(a != b for a, b in zip(*out)) * 100 / len(out[0])
        print(f'{name} {st:+d} changed {changed:.1f}%\n  base {row[0]}\n  cand {row[1]}', flush=True)
for (kind, st, label), (lags, head, repeats, echo) in sorted(total.items()):
    print(f'TOTAL {kind:3s} {st:+3d} {label} n {len(lags)} lag p50 {pct(lags, .5):.1f} p95 {pct(lags, .95):.1f} '
          f'std {statistics.pstdev(lags):.2f} rep {repeats} echo {echo} head p50 {pct(head, .5):.1f} p95 {pct(head, .95):.1f}')
