#!/usr/bin/env python3
"""09-live: фрагменты «эталон против BuzzRig» для слепого сравнения.

usage: python3 -I make_listening.py <docs/archive основного дерева> <cand_wav_dir> <out_dir> <key_dir> [seed] [--dynamic2]
Каждая пара nn/A.wav, nn/B.wav приведена к одному RMS (пик не выше −1 dBFS), моно (левый канал), 48 кГц, 24 бита.
Кто где — только в <key_dir>/key.csv. Звук в репозиторий не добавлять.
"""
import argparse, array, csv, math, random, subprocess, wave
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
for name in ('archive', 'candidate', 'output', 'key'):
    parser.add_argument(name, type=Path)
parser.add_argument('seed', nargs='?', type=int)
parser.add_argument('--dynamic2', action='store_true', help='добавить три окна на ±2 полутонах')
args = parser.parse_args()
arch, cand, out, keydir = args.archive, args.candidate, args.output, args.key
rng = random.Random(args.seed)
ref = arch / 'v2/runs/2026-12-19-v2/raw/reference'
src = {'tr_m12_A02': ref / 'tr_m12_A02.wav', 'tr_p07_A06': ref / 'tr_p07_A06.wav',
       'v1_dyn_+12': arch / 'raw/dynamic_transpose_12.flac'}
frag = [('tr_m12_A02', 9.2, 10.8), ('tr_m12_A02', 11.7, 13.0), ('tr_m12_A02', 12.7, 14.2), ('tr_m12_A02', 36.0, 37.3),
        ('tr_m12_A02', 37.0, 38.4), ('v1_dyn_+12', 4.2, 5.0), ('v1_dyn_+12', 9.8, 12.1), ('tr_p07_A06', 5.6, 6.4),
        ('tr_p07_A06', 6.6, 7.5), ('tr_p07_A06', 10.9, 11.7)]
if args.dynamic2:
    for st in (2, -2):
        src[f'v1_dyn_{st:+03d}'] = arch / f'raw/dynamic_transpose_{st}.flac'
    frag.extend([('v1_dyn_+02', 9.7, 10.4), ('v1_dyn_+02', 10.4, 12.1),
                 ('v1_dyn_-02', 9.7, 10.4)])


def dec(p):
    a = array.array('f')
    a.frombytes(subprocess.check_output(['ffmpeg', '-v', 'error', '-i', str(p), '-af', 'pan=mono|c0=c0',
                                         '-ar', '48000', '-f', 'f32le', '-']))
    return a


def write(p, x):
    with wave.open(str(p), 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(3)
        w.setframerate(48000)
        w.writeframes(b''.join(int(round(max(-1, min(1, v)) * 8388607)).to_bytes(3, 'little', signed=True) for v in x))


order = list(range(len(frag)))
rng.shuffle(order)
if (keydir / 'key.csv').exists() or any((out / f'{i:02d}').exists() for i in range(1, len(order) + 1)):
    parser.error('Для нового сравнения нужны свободные пути к парам и ключу')
keydir.mkdir(parents=True, exist_ok=True)
rows, cache = [], {}
for n, i in enumerate(order, 1):
    case, t0, t1 = frag[i]
    pair = {}
    for name, p in (('reference', src[case]), ('buzzrig', cand / f'{case}_plugin_f_c0.wav')):
        if p not in cache:
            cache[p] = dec(p)
        x = list(cache[p][int(t0 * 48000):int(t1 * 48000)])
        for k in range(480):
            x[k] *= k / 480
            x[-1 - k] *= k / 480
        pair[name] = x
    rms = {k: math.sqrt(sum(v * v for v in x) / len(x)) for k, x in pair.items()}
    peak = max(max(map(abs, x)) / rms[k] for k, x in pair.items())
    target = min(10 ** (-20 / 20), 10 ** (-1 / 20) / peak)
    names = ['reference', 'buzzrig']
    rng.shuffle(names)
    d = out / f'{n:02d}'
    d.mkdir(parents=True)
    for letter, name in zip('AB', names):
        g = target / rms[name]
        write(d / f'{letter}.wav', [v * g for v in pair[name]])
        rows.append([f'{n:02d}', letter, name, case, t0, t1, f'{20 * math.log10(g):.2f}'])
with (keydir / 'key.csv').open('x', newline='') as f:
    w = csv.writer(f)
    w.writerow(['pair', 'letter', 'source', 'case', 'from_s', 'to_s', 'gain_db'])
    w.writerows(rows)
print(f'{len(order)} пар в {out}, ключ в {keydir}/key.csv')
