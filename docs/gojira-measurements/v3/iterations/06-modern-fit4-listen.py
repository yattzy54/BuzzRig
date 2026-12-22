#!/usr/bin/env python3
"""06-modern-fit4 · blind triplets for listening: Rabea X Modern / old core (f30991a) / new core, on live DI.
  <venv>/bin/python 06-modern-fit4-listen.py <old fuzz_test> <new fuzz_test> <DI dir> <new output dir>   (numpy, scipy, pedalboard, the AU)
Writes NN-name/{X,Y,Z}.wav (48 kHz float32, two equal channels) and key.csv; refuses an existing output directory. Loudness: BS.1770-4
integrated, all files at one level, peak <= -1 dBFS. The reference is inverted by the plug-in: turned back so that switching does not click."""
import csv, importlib.util, random, subprocess, sys, tempfile
from pathlib import Path
import numpy as np
from scipy.signal import lfilter
HERE = Path(__file__).resolve().parent; SR = 48000; TARGET = -20.0
sp = importlib.util.spec_from_file_location('host', HERE/'06-modern-fit4-host.py'); host = importlib.util.module_from_spec(sp); sp.loader.exec_module(host); base = host.base
CASES = [('01-A02', 'DI_A02.wav', 24, 36, 50), ('02-B01', 'DI_B01.wav', 12, 24, 50), ('03-A06', 'DI_A06.wav', 24, 37, 50), ('04-A02-fuzz100', 'DI_A02.wav', 24, 36, 100)]
def lufs(x):   # two equal channels, 48 kHz coefficients of BS.1770-4
    y = lfilter([1.53512485958697, -2.69169618940638, 1.19839281085285], [1, -1.69065929318241, .73248077421585], x); y = lfilter([1, -2, 1], [1, -1.99004745483398, .99007225036621], y)
    p = np.array([2*np.mean(y[i:i+19200]**2) for i in range(0, len(y)-19199, 4800)]); l = -.691+10*np.log10(p+1e-20); g = p[l > -70]
    return -.691+10*np.log10(np.mean(p[(l > -70) & (l > -.691+10*np.log10(np.mean(g))-10)]))
def main():
    bins = sys.argv[1:3]; di, out = Path(sys.argv[3]), Path(sys.argv[4]); assert not out.exists(), f'{out} exists'
    R = host.Rabea(); tmp = Path(tempfile.mkdtemp()); rng = random.SystemRandom(); takes = []
    for name, f, a, b, fz in CASES:
        sr, x, _, _ = base.read_wav(di/f); assert sr == SR; pre = 2*SR; x = np.concatenate([x[a*SR-pre:b*SR], np.zeros(16)])   # 2 s of the same take as run-in
        ys = [('Rabea X Modern', -R.render(x, p68=fz/100))]
        for lab, bn in zip(('BuzzRig old core f30991a', 'BuzzRig new core 06-modern-fit4'), bins):
            base.write_wav_f32(tmp/'i.wav', x, x, SR); subprocess.run([bn, '--render', tmp/'i.wav', tmp/'o.wav', 'mode=1', f'fuzz={fz}'], check=True); ys.append((lab, np.concatenate([base.read_wav(tmp/'o.wav')[1][4:], np.zeros(4)])))
        k = np.linspace(0, 1, 960); n = (b-a)*SR
        for i, (lab, y) in enumerate(ys):
            y = y[pre:pre+n].copy(); y[:960] *= k; y[-960:] *= k[::-1]; ys[i] = (lab, y, lufs(y))
        takes.append((name, f, a, b, fz, ys))
    pk = lambda y: 20*np.log10(np.max(np.abs(y))); target = min([TARGET]+[l-pk(y)-1.05 for t in takes for _, y, l in t[5]]); out.mkdir(parents=True)
    with open(out/'key.csv', 'x', newline='') as fh:
        w = csv.writer(fh); w.writerow('folder file source di start_s end_s fuzz_percent gain_db lufs peak_dbfs'.split())
        for name, f, a, b, fz, ys in takes:
            (out/name).mkdir(); rng.shuffle(ys)
            for letter, (lab, y, l) in zip('XYZ', ys):
                z = y*10**((target-l)/20); p = out/name/f'{letter}.wav'; base.write_wav_f32(p, z, z, SR); q = base.read_wav(p)[1]   # verify what was written
                assert abs(lufs(q)-target) < .05 and pk(q) <= -1; w.writerow([name, letter, lab, f, a, b, fz, f'{target-l:+.2f}', f'{lufs(q):.2f}', f'{pk(q):.1f}'])
if __name__ == '__main__': main()
