"""21-nfb: how the reference amp and the built-in one change with level, Presence and Depth. NumPy; no REAPER, no plugin builds.

python3 21-nfb.py capture WORK ARCHIVE [JOBS]   render (the reference: installed AU in the offline host 11-cln-auhost.mm)
python3 21-nfb.py analyze WORK                  tables to stdout, 21-nfb.csv into WORK
ARCHIVE  docs/archive of the main checkout, read only. WORK: about 4 GB, delete afterwards.
Before that, once:  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build --target buzzrig_nam_probe
"""
import csv
import hashlib
import json
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import shlex
import subprocess
import sys
import numpy as np

here = Path(__file__).resolve().parent
root = here.parents[3]
build = root / 'build'
work = Path(sys.argv[2]).resolve()
SR = 48000
LEVELS = (-36, -24, -12, -6)
# Multiples of 4 Hz: whole periods in the 0.25 s window. Not divisors of 48 kHz from 500 Hz up, so that folded harmonics miss the true ones.
FREQ = (40, 52, 64, 80, 100, 124, 160, 200, 252, 316, 400, 508, 632, 804, 1004, 1252, 1604, 2004, 2504, 3152, 4004, 5004, 6304, 7996)
TONE, GAP, WIN = 28800, 9600, 12000
DI, DI_GAIN, DI_LEN = ('A01', 'A04', 'B01'), (-12, 0, 6), 10 * SR
F0, QUIET, BURST, LEAD, REST = 220, -60, 14400, 48000, 57600
THIRDS = np.array([80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300])


def lin(db): return 10 ** (np.asarray(db) / 20)
def dB(x): return 20 * np.log10(np.maximum(np.abs(x), 1e-12))


def bursts(loud, silent):
    """Quiet tone with a passage at each level; silent: nothing for the first half of REST after every passage."""
    x = lin(QUIET) * np.ones(LEAD + len(LEVELS) * (BURST + REST))
    for i, level in enumerate(LEVELS):
        a = LEAD + i * (BURST + REST)
        if loud: x[a:a + BURST] = lin(level)
        if silent: x[a + BURST:a + BURST + REST // 2] = 0
    return x * np.sin(2 * np.pi * F0 * np.arange(len(x)) / SR)


def stimulus(archive):
    t = np.arange(TONE) / SR
    fade = np.minimum(1, np.minimum(np.arange(TONE), np.arange(TONE)[::-1]) / 240)
    parts, at = [], {}
    def add(name, x):
        at[name] = sum(map(len, parts))
        parts.extend((x, np.zeros(SR)))
    add('tones', np.concatenate([np.concatenate((lin(l) * fade * np.sin(2 * np.pi * f * t), np.zeros(GAP))) for l in LEVELS for f in FREQ]))
    for loud in (0, 1):
        for silent in (0, 1): add(f'burst{loud}{silent}', bursts(loud, silent))
    for name in DI:
        path = archive / f'v2/ab-verification/work/in/DI_{name}.wav'
        print(path.name, hashlib.sha256(path.read_bytes()).hexdigest())
        raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', path, '-af', 'pan=mono|c0=c0', '-ar', str(SR), '-f', 'f32le', '-'], check=True, capture_output=True).stdout
        x = np.frombuffer(raw, '<f4').astype(float)
        energy = np.concatenate(([0], np.cumsum(x ** 2)))
        step = np.arange(0, len(x) - DI_LEN, SR // 4)
        start = int(step[np.argmax(energy[step + DI_LEN] - energy[step])])
        x = x[start:start + DI_LEN]
        print(f'  {start / SR:.2f} s + 10 s, peak {dB(abs(x).max()):.1f} dBFS')
        for g in DI_GAIN: add(f'{name}{g:+d}', x * lin(g))
    return np.concatenate(parts).astype('<f4'), at


KNOBS = {'mid': (.5, .5), 'P0': (0, .5), 'P1': (1, .5), 'D0': (.5, 0), 'D1': (.5, 1)}
# name: reference (Amp Type, first index of gain, presence, depth, master) or our (channel, law)
REF = {'CLN': (0, 36, None, None, None), 'RST': (.5, 41, 46, 47, 45), 'HOT': (1, 49, 54, 55, 53)}
OUR = {'CLEAN': (0, 'new'), 'RHYTHM': (1, 'new'), 'LEAD': (2, 'new'), 'BUZZ': (3, 'new'), 'HOTold': (2, 'legacy')}


def cases():
    for amp in (*REF, *OUR):
        for knob in KNOBS:
            if amp == 'CLN' and knob != 'mid': continue # the reference CLN has no Presence and no Depth
            for block in (64, 512):
                for rep in (1, 2, 3): yield amp, knob, .5, .5, block, rep
            if amp not in ('CLN', 'CLEAN', 'HOTold'):
                yield amp, knob, .25, .5, 512, 1 # less drive before the last stages
                yield amp, knob, .5, 1, 512, 1   # Master at maximum


def capture():
    archive = Path(sys.argv[3])
    jobs = int(sys.argv[4]) if len(sys.argv) > 4 else 5
    work.mkdir(parents=True, exist_ok=True)
    commands = subprocess.run(['ninja', '-C', build, '-t', 'commands', 'buzzrig_nam_probe'], check=True, capture_output=True, text=True).stdout.splitlines()
    compile_line = next(s for s in commands if s.endswith('tests/buzzrig_nam_probe.cpp'))
    link_line = next(s for s in commands if '-o buzzrig_nam_probe ' in s)
    args = shlex.split(compile_line)
    for flag in ('-MF', '-MT', '-o', '-c'):
        i = args.index(flag)
        del args[i:i + 2]
    args.remove('-MD')
    subprocess.run([*args, '-c', here / '21-nfb.cpp', '-o', work / 'amp.o'], check=True, cwd=build)
    link = link_line.replace('CMakeFiles/buzzrig_nam_probe.dir/tests/buzzrig_nam_probe.cpp.o', shlex.quote(str(work / 'amp.o')))
    subprocess.run(link.replace('-o buzzrig_nam_probe ', f'-o {shlex.quote(str(work / "amp"))} '), shell=True, check=True, cwd=build)
    host = (here / '11-cln-auhost.mm').read_text()
    if host.count('N=512;') != 1: sys.exit('11-cln-auhost.mm has changed')
    for block in (64, 512):
        (work / f'host{block}.mm').write_text(host.replace('N=512;', f'N={block};'))
        subprocess.run(['clang++', '-std=c++17', '-O2', '-framework', 'AudioToolbox', '-framework', 'Cocoa', work / f'host{block}.mm', '-o', work / f'host{block}'], check=True)

    base = {}
    for line in (archive / 'parameters.tsv').read_text().splitlines()[1:]:
        c = line.split('\t')
        if int(c[0]) < 138: base[int(c[0])] = [c[1], float(c[2])] # the rest is added by REAPER
    for i in (2, 5, 7, 8, 12, 16, 17, 21, 25, 27, 32, 33, 57, 83, 120, 121, 132): base[i][1] = 0
    for i in (0, 1, 4, *range(36, 57)): base[i][1] = .5
    x, at = stimulus(archive)
    x = x.tobytes()
    print('input', hashlib.sha256(x).hexdigest(), f'{len(x) / 4 / SR:.0f} s')
    seen = {}

    def one(case):
        amp, knob, gain, master, block, rep = case
        name = '_'.join(map(str, case))
        pres, depth = KNOBS[knob]
        latency = 0
        if amp in REF:
            kind, g, p, d, m = REF[amp]
            v = {i: b[1] for i, b in base.items()} | {32: 1, 34: kind, g: gain}
            if p: v |= {p: pres, d: depth, m: master}
            tsv = work / f'{name}.tsv'
            tsv.write_text(''.join(f'{i}\t{base[i][0]}\t{v[i]:.9g}\n' for i in sorted(v)))
            r = subprocess.run([work / f'host{block}', tsv, '1'], input=x, capture_output=True, check=True)
            tsv.unlink()
            y = np.frombuffer(r.stdout, '<f4')[::2]
            latency = 57 # measured against the recordings of 19.12; the host asks too early and prints 36
        else:
            channel, law = OUR[amp]
            r = subprocess.run([work / 'amp', *map(str, (channel, law, block, gain * 10, pres * 10, depth * 10, master * 10))], input=x, capture_output=True, check=True)
            y = np.frombuffer(r.stdout, '<f4')
        assert len(y) * 4 == len(x) and np.isfinite(y).all()
        return name, hashlib.sha256(y.tobytes()).hexdigest(), latency, y

    with ThreadPoolExecutor(jobs) as pool:
        for name, digest, latency, y in pool.map(one, list(cases())):
            if digest not in {s[0] for s in seen.values()}: y.tofile(work / f'{digest[:16]}.f32')
            seen[name] = (digest, latency)
    (work / 'index.json').write_text(json.dumps({'at': at, 'renders': seen}, indent=1))
    print(len(seen), 'renders,', len({s[0] for s in seen.values()}), 'different')


def analyze():
    index = json.loads((work / 'index.json').read_text())
    at, renders = index['at'], index['renders']
    x = {}
    rows = []

    def load(amp, knob='mid', gain=.5, master=.5, block=512, rep=1):
        digest, latency = renders[f'{amp}_{knob}_{gain}_{master}_{block}_{rep}']
        if digest not in x:
            y = np.fromfile(work / f'{digest[:16]}.f32', '<f4').astype(float)
            x[digest] = np.concatenate((y[latency:], np.zeros(latency)))
        return x[digest]

    tone_cache = {}
    def tones(*case, **kw):
        """[level, frequency, harmonic 1..9], dBFS; nan above 20 kHz"""
        key = (case, tuple(kw.items()))
        if key not in tone_cache:
            y, out = load(*case, **kw), np.full((len(LEVELS), len(FREQ), 9), np.nan)
            for l in range(len(LEVELS)):
                for i, f in enumerate(FREQ):
                    end = at['tones'] + (l * len(FREQ) + i) * (TONE + GAP) + TONE - 300
                    s = np.abs(np.fft.rfft(y[end - WIN:end])) * 2 / WIN
                    for h in range(1, 10):
                        if f * h <= 20000: out[l, i, h - 1] = dB(s[f * h // 4])
            tone_cache[key] = out
        return tone_cache[key]

    def dip(*case, **kw):
        """How much quieter the quiet tone passes after the passage, dB; [level][ms]. The tail of the passage is subtracted as in 21-sag."""
        y, n = load(*case, **kw), len(bursts(0, 0))
        part = {k: y[at[f'burst{k}']:at[f'burst{k}'] + n] for k in ('00', '01', '10', '11')}
        diff = [part[a] - part[b] for a, b in (('10', '11'), ('00', '01'))]
        period, out = round(SR / F0), []
        for l in range(len(LEVELS)):
            end, line = LEAD + l * (BURST + REST) + BURST, []
            for ms in (0, 5, 10, 20, 30, 50, 100, 200):
                s = end + ms * 48
                ref = np.exp(-2j * np.pi * F0 * np.arange(s, s + 3 * period) / SR) # three periods, 13.6 ms
                line.append(dB(np.dot(diff[0][s:s + 3 * period], ref)) - dB(np.dot(diff[1][s:s + 3 * period], ref)))
            out.append(line)
        return np.array(out)

    def frames(y, n=8192):
        return np.fft.rfft(np.lib.stride_tricks.sliding_window_view(y, n)[::n // 4] * np.hanning(n), axis=1)

    edges = [(np.fft.rfftfreq(8192, 1 / SR) >= b * 2 ** (-1 / 6)) & (np.fft.rfftfreq(8192, 1 / SR) < b * 2 ** (1 / 6)) for b in THIRDS]
    def thirds(p): return np.array([10 * np.log10(p[e].sum() + 1e-30) for e in edges])

    def di(y, name, gain): return y[at[f'{name}{gain:+d}']:][:DI_LEN]

    amps = (*REF, *OUR)
    print('\n1. Repeats and blocks: largest difference of samples, dBFS')
    for amp in amps:
        knobs = ('mid',) if amp == 'CLN' else KNOBS
        d = {b: max(np.abs(load(amp, k, block=b, rep=r) - load(amp, k, block=b)).max() for k in knobs for r in (2, 3)) for b in (64, 512)}
        blocks = max(np.abs(load(amp, k, block=64) - load(amp, k)).max() for k in knobs)
        spread = max(np.nanmax(np.abs(tones(amp, k, block=b, rep=r) - tones(amp, k))[..., 0]) for k in knobs for b in (64, 512) for r in (1, 2, 3))
        print(f'{amp:7s} repeats 64 {dB(d[64]):7.1f}  512 {dB(d[512]):7.1f}  64 against 512 {dB(blocks):7.1f}  fundamental, all six renders: {spread:.4f} dB')
        rows.append(('spread', amp, '', '', '', spread))

    print('\n2. Gain of the fundamental against -36 dBFS, dB (knobs 5)')
    print(f'{"":14s}' + ''.join(f'{f:7d}' for f in FREQ))
    for amp in amps:
        g = tones(amp)[..., 0] - np.array(LEVELS)[:, None]
        print(f'{amp:7s} {"-36 abs":6s}' + ''.join(f'{v:7.1f}' for v in g[0]))
        for l in (1, 2, 3): print(f'{"":8s}{LEVELS[l]:6d}' + ''.join(f'{v:7.1f}' for v in g[l] - g[0]))
        rows += [('gain', amp, 'mid', LEVELS[l], f, g[l, i]) for l in range(4) for i, f in enumerate(FREQ)]

    print('\n3. H2..H9 against the fundamental, dB (knobs 5)')
    for amp in amps:
        t = tones(amp)
        for f in (80, 200, 1004):
            i = FREQ.index(f)
            for l in range(4): print(f'{amp:7s} {f:5d} Hz {LEVELS[l]:4d}  ' + ''.join(f'{v:7.1f}' for v in t[l, i, 1:] - t[l, i, 0]))
        rows += [(f'H{h + 1}', amp, 'mid', LEVELS[l], f, t[l, i, h] - t[l, i, 0]) for l in range(4) for i, f in enumerate(FREQ) for h in range(1, 9) if np.isfinite(t[l, i, h])]

    print('\n4. Presence and Depth from 0 to 10: change of the fundamental, dB, and what a filter after the amp cannot explain')
    for amp in amps:
        if amp == 'CLN': continue
        for knob in 'PD':
            for gain, master in ((.5, .5), (.25, .5), (.5, 1)):
                if f'{amp}_{knob}1_{gain}_{master}_512_1' not in renders: continue
                d = tones(amp, knob + '1', gain, master) - tones(amp, knob + '0', gain, master)
                f1 = d[..., 0]
                tag = f'{amp:7s} {knob} G{gain * 10:g} M{master * 10:g}'
                for l in range(4): print(f'{tag:20s}{LEVELS[l]:4d}' + ''.join(f'{v:6.1f}' for v in f1[l]))
                span = np.ptp(f1, axis=0)
                # A filter after the amp changes harmonic h of f by the same dB as a fundamental at h * f.
                rest = [d[l, i, h] - np.interp(np.log(f * (h + 1)), np.log(FREQ), f1[0]) for l in range(4) for i, f in enumerate(FREQ) for h in range(1, 9)
                        if f * (h + 1) <= FREQ[-1] and min(tones(amp, knob + v, gain, master)[l, i, h] - tones(amp, knob + v, gain, master)[l, i, 0] for v in '01') > -50]
                print(f'{tag:20s} change with level: max {span.max():.2f} dB at {FREQ[int(span.argmax())]} Hz, median {np.median(span):.2f};  harmonics off the filter: '
                      f'median {np.median(np.abs(rest)):.2f}, p95 {np.percentile(np.abs(rest), 95):.2f} dB ({len(rest)})')
                rows += [('knob', amp, f'{knob} G{gain} M{master}', LEVELS[l], f, f1[l, i]) for l in range(4) for i, f in enumerate(FREQ)]

    print('\n5. Quiet 220 Hz after a passage, dB against no passage; windows of 13.6 ms from 0 5 10 20 30 50 100 200 ms')
    for amp in amps:
        for knob in ('mid',) if amp == 'CLN' else KNOBS:
            d = dip(amp, knob)
            for l in range(4):
                print(f'{amp:7s} {knob:3s} {LEVELS[l]:4d}  ' + ''.join(f'{v:8.2f}' for v in d[l]))
                rows += [('dip', amp, knob, LEVELS[l], ms, v) for ms, v in zip((0, 5, 10, 20, 30, 50, 100, 200), d[l])]

    print('\n6. DI: Presence, Depth and Master; "with level" is the change of the effect of the knob over -12, 0 and +6 dB of the same DI')
    def move(tag, a, b):
        effect, left = {}, []
        for name in DI:
            for g in DI_GAIN:
                A, B = frames(di(a, name, g)), frames(di(b, name, g))
                pa, pb = (abs(A) ** 2).sum(0), (abs(B) ** 2).sum(0)
                effect[name, g] = thirds(pb) - thirds(pa)
                # What is left of output b after the best fixed filter on output a, 80 Hz .. 8 kHz.
                rest = (pb - abs((A.conj() * B).sum(0)) ** 2 / (pa + 1e-30))[14:1366]
                left.append(10 * np.log10(rest.sum() / pb[14:1366].sum()))
        span = np.max([np.ptp([effect[n, g] for g in DI_GAIN], axis=0) for n in DI], axis=0)
        peak = max(dB(abs(y).max()) for y in (a, b))
        print(f'{tag:27s} with level: max {span.max():.2f} dB at {THIRDS[span.argmax()]:4d} Hz, {(span >= 1).sum():2d} thirds from 1 dB; '
              f'left after one filter: {min(left):6.1f}..{max(left):6.1f} dB; peak {peak:+.1f} dBFS')
        rows.extend(('di-knob', amp, f'{tag.split(maxsplit=1)[1]} {n}', g, int(t), v) for (n, g), e in effect.items() for t, v in zip(THIRDS, e))
    for amp in amps:
        if amp == 'CLN': continue
        for gain, master in ((.5, .5), (.25, .5), (.5, 1)):
            if f'{amp}_P1_{gain}_{master}_512_1' not in renders: continue
            for knob in 'PD':
                for a, b in (('0', '1'), ('0', 'mid'), ('mid', '1')):
                    x0, x1 = (load(amp, k if k == 'mid' else knob + k, gain, master) for k in (a, b))
                    move(f'{amp} {knob} {"5" if a == "mid" else "0"}-{"5" if b == "mid" else "10"} G{gain * 10:g} M{master * 10:g}', x0, x1)
        if f'{amp}_mid_0.5_1_512_1' in renders: move(f'{amp} Master 5-10 G5', load(amp), load(amp, master=1))

    print('\n7. DI: how the spectrum changes when the player is 12 dB softer or 6 dB louder (mean of the thirds removed), dB')
    change = {}
    print(f'{"":19s}' + ''.join(f'{t:6d}' for t in THIRDS))
    for amp in amps:
        for name in DI:
            s = {g: thirds((abs(frames(di(load(amp), name, g))) ** 2).sum(0)) for g in DI_GAIN}
            for g in (-12, 6):
                e = s[g] - s[0]
                change[amp, name, g] = e
                rows += [('di-level', amp, name, g, int(t), v) for t, v in zip(THIRDS, e)]
                print(f'{amp:7s} {name} {g:+3d} {e.mean():+5.1f}' + ''.join(f'{v:6.1f}' for v in e - e.mean()))
    print('reference against ours: RMS and worst third of the difference in shape, difference in loudness')
    for ref, our in (('CLN', 'CLEAN'), ('RST', 'RHYTHM'), ('HOT', 'LEAD'), ('HOT', 'HOTold')):
        for name in DI:
            for g in (-12, 6):
                d = change[our, name, g] - change[ref, name, g]
                s = d - d.mean()
                print(f'{ref}-{our:7s} {name} {g:+3d}  RMS {np.sqrt(np.mean(s ** 2)):.2f}  worst {s[abs(s).argmax()]:+.2f} at {THIRDS[abs(s).argmax()]} Hz  level {d.mean():+.2f}')
    with (work / '21-nfb.csv').open('w', newline='') as f:
        w = csv.writer(f)
        w.writerow(('metric', 'amp', 'setting', 'level_db', 'hz_or_ms', 'value_db'))
        w.writerows((*r[:5], f'{r[5]:.4f}') for r in rows)


{'capture': capture, 'analyze': analyze}[sys.argv[1]]()
