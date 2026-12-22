#!/usr/bin/env python3
"""09-hq-retouch: слепые пары «эталон против HQ» для касания A02 12,388-12,448 с.

usage: python3 -I 09-hq-retouch-listening.py IN.wav REF_DIR PITCH_CLI WORK_DIR OUT_DIR [seed]
Пары NN/{A,B}.wav: моно, 48 кГц, 24 бита, один RMS окна 11,7-13,0 с; ключ в OUT_DIR/key.csv (открыть после ответов).
wide = 11,7-13,0 с; tight = 12,30-12,50 с, четыре повтора через 0,4 с, громче на 4-6 дБ: дальше предел пика (касание около -50 дБFS).
Существующие файлы не перезаписываются. Звук в Git не добавлять."""
import array, csv, hashlib, math, random, subprocess, sys, wave
from pathlib import Path

src, refs, cli, work, out = (Path(a) for a in sys.argv[1:6])
rng = random.Random(int(sys.argv[6]) if len(sys.argv) > 6 else 1222)
SR = 48000
sha = lambda p: hashlib.sha256(Path(p).read_bytes()).hexdigest()


def dec(p):
    a = array.array('f')
    a.frombytes(subprocess.check_output(['ffmpeg', '-v', 'error', '-i', str(p), '-af', 'pan=mono|c0=c0',
                                         '-ar', str(SR), '-f', 'f32le', '-']))
    return a


def cut(x, a, b):
    y = list(x[int(a * SR):int(b * SR)])
    for k in range(240):
        y[k] *= k / 240
        y[-1 - k] *= k / 240
    return y


def write(p, x):
    with open(p, 'xb') as f, wave.open(f, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(3); w.setframerate(SR)
        w.writeframes(b''.join(int(round(max(-1, min(1, v)) * 8388607)).to_bytes(3, 'little', signed=True) for v in x))


work.mkdir(parents=True, exist_ok=True); out.mkdir(parents=True)
print('in ', sha(src)); print('cli', sha(cli))
items = []
for case, st in (('tr_m12_A02', -12), ('tr_m05_A02', -5), ('tr_p07_A02', 7)):
    c = work / f'{case}.wav'
    subprocess.run([str(cli), str(src), str(c), str(st), 'ultra', '35', '100', '0'], check=True, stdout=subprocess.DEVNULL)
    print(case, 'ref', sha(refs / f'{case}.wav'), 'cand', sha(c))
    raw = {'reference': dec(refs / f'{case}.wav'), 'hq': dec(c)}
    wide = {k: cut(x, 11.7, 13.0) for k, x in raw.items()}
    g = {k: 0.1 / math.sqrt(sum(v * v for v in y) / len(y)) for k, y in wide.items()}
    lim = min(1.0, min(0.891 / (max(map(abs, y)) * g[k]) for k, y in wide.items()))
    items.append((case, 'wide', {k: [v * g[k] * lim for v in y] for k, y in wide.items()}))
    tight = {k: [v * g[k] * lim * 7.943 for v in cut(x, 12.30, 12.50)] for k, x in raw.items()}
    pk = max(max(map(abs, y)) for y in tight.values())
    s = min(1.0, 0.891 / pk)
    print(case, 'tight peak', round(pk, 3), 'extra gain', round(20 * math.log10(7.943 * s), 1), 'dB')
    items.append((case, 'tight', {k: ([v * s for v in y] + [0.0] * int(0.4 * SR)) * 4 for k, y in tight.items()}))
rng.shuffle(items)
rows = []
for n, (case, kind, pair) in enumerate(items, 1):
    names = list(pair); rng.shuffle(names)
    d = out / f'{n:02d}-{kind}'; d.mkdir()
    for letter, name in zip('AB', names):
        write(d / f'{letter}.wav', pair[name])
    rows.append([n, case, kind, *names])
with open(out / 'key.csv', 'x', newline='') as f:
    csv.writer(f).writerows([['pair', 'case', 'kind', 'A', 'B'], *rows])
