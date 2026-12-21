"""M3 baseline/candidate comparison, run from root; requires ffmpeg and the core test binary."""
import math
import pathlib
import random
import struct
import subprocess
import sys
import wave

work = pathlib.Path(sys.argv[1])
work.mkdir(parents=True, exist_ok=True)
renderer, candidate = sys.argv[2:4]
sr = 48000
rng = random.Random(42)


def write_wav(path, values, channels):
    with wave.open(str(path), 'wb') as out:
        out.setparams((channels, 2, sr, 0, 'NONE', 'not compressed'))
        out.writeframes(b''.join(struct.pack('<h', round(v * 32767)) * channels for v in values))


def raw(path, target):
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', str(path), '-af', 'pan=mono|c0=c0',
                    '-ar', str(sr), '-f', 'f32le', str(target)], check=True)
    data = target.read_bytes()
    return struct.unpack(f'<{len(data)//4}f', data)


def read_raw(path):
    data = path.read_bytes()
    return struct.unpack(f'<{len(data)//4}f', data)


def rms_db(values):
    return 10 * math.log10(max(1e-30, sum(v*v for v in values) / len(values)))


def compare(label, main, key):
    main_wav, key_wav = work / f'{label}-main.wav', work / f'{label}-key.wav'
    write_wav(main_wav, main, 2)
    write_wav(key_wav, key, 1)
    main_raw, key_raw = work / f'{label}-main.raw', work / f'{label}-key.raw'
    main = raw(main_wav, main_raw)
    key = raw(key_wav, key_raw)
    old_wav = work / f'{label}-legacy.wav'
    subprocess.run([renderer, '--all-off', '--in', str(main_wav), '--out', str(old_wav),
                    '--set', 'gateThresh=-42', '--block', '512', '--print-latency', '--alloc-check', '--quiet'], check=True)
    old = raw(old_wav, work / f'{label}-legacy.raw')
    new_raw = work / f'{label}-candidate.raw'
    subprocess.run([candidate, str(main_raw), str(key_raw), str(new_raw)], check=True)
    new = read_raw(new_raw)
    # Align renderer's existing 58-sample latency; core is zero lookahead.
    old = old[58:]
    if label == 'synthetic':
        windows = [('silence', .70, .90), ('5 ms', .151, .155), ('20 ms', .301, .320), ('100 ms', .501, .600)]
    else:
        loudest = max(range(0, len(key)-sr, sr), key=lambda i: sum(v*v for v in key[i:i+sr])) / sr
        windows = [('loudest DI second + synthetic main', loudest, loudest+1),
                   ('appended silent key', len(main)/sr-.3, len(main)/sr-.1)]
    for tag, start, end in windows:
        a, b = round(start*sr), round(end*sr)
        baseline, result = rms_db(old[a:b])-rms_db(main[a:b]), rms_db(new[a:b])-rms_db(main[a:b])
        print(f'{label} {tag}: legacy {baseline:+.3f} dB, candidate {result:+.3f} dB', flush=True)
        if 'silence' in tag or 'silent key' in tag:
            assert abs(result + 60) <= 1
    assert all(math.isfinite(x) for x in new)


main = [.08*math.sin(2*math.pi*440*i/sr)+.01*rng.gauss(0, 1) for i in range(sr)]
key = [next((.1*math.cos(2*math.pi*1000*(i-start)/sr) for start, n in
             ((7200, 240), (14400, 960), (24000, 4800)) if start <= i < start+n), 0) for i in range(sr)]
compare('synthetic', main, key)
for name in ['A02', 'B02']:
    di = pathlib.Path(f'docs/archive/v2/ab-verification/work/in/DI_{name}.wav')
    key = list(raw(di, work / f'{name}-source.raw')) + [0.0]*sr
    key = [max(-1, min(.999, v)) for v in key]
    main = [.08*math.sin(2*math.pi*440*i/sr)+.01*rng.gauss(0, 1) for i in range(len(key))]
    compare(name, main, key)
