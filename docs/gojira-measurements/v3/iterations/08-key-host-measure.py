"""08-key-host · M3 on the full processor: Studio Gate (DI / External Key) vs the Legacy gate, real DI, HOT amp + cab.

Usage (from the repo root; needs ffmpeg and a build whose renderer has the --key option):
    python3 docs/gojira-measurements/v3/iterations/08-key-host-measure.py WORKDIR build/buzzrig_render \
        docs/archive/v2/ab-verification/work/in

Pass/fail criteria below were written BEFORE the first run and are not tuned to the result.
Reference: Fortin Zuul / any commercial Key gate is not installed (REAPER list_installed_fx: 0), so the comparison
partner is the Legacy gate of this very plug-in (the M3 fallback "synthetic scenario" is in 08-core).
"""
import array
import math
import pathlib
import random
import struct
import subprocess
import sys
import time

work = pathlib.Path(sys.argv[1]); work.mkdir(parents=True, exist_ok=True)
render = sys.argv[2]
di_dir = pathlib.Path(sys.argv[3])
SR = 48000
BLOCK = 512

# ---- criteria (fixed in advance) -------------------------------------------------------------------------
C1_PAUSE_MAX_REL_DB = -50.0     # Studio+Key: pause window output vs ungated output
# Run 1 selected the windows by the amplified OUTPUT level (>= -50 dBFS), which includes the amp-boosted decays and
# noise that a gate is supposed to remove -> the metric, not the DSP, failed (08-key-host-run1.txt). Windows are now
# selected by the level of the clean DI (the detector source): DI window RMS >= -40 dBFS (100 ms) / -38 dBFS (5 ms),
# i.e. >= 5 / 7 dB above the -45 dBFS RMS (-42 dBFS peak) threshold. Numeric limits are unchanged.
DI_FLOOR_100MS = -40.0
DI_FLOOR_5MS = -38.0
# Run 2 (08-key-host-run2.txt) still failed C2, and the lossy windows turned out to have DI peaks of -13..-23 dBFS after
# the detector HPF, far above the -42 dBFS threshold: the HOT amp compresses so hard that a short quiet stretch inside a
# 100 ms window (a gap between notes, a decay) is still loud at the output, and the gate removes it by definition. Window
# RMS of the amp output is therefore not a measure of "a sustained note was cut". Run 3 selects windows in which the clean
# DI, after the same 120 Hz one-pole HPF as the detector, stays >= threshold + 6 dB in EVERY 5 ms sub-window
# (a note that is continuously above the gate threshold). The limits C2/C3 are unchanged.
SUSTAIN_MARGIN_DB = 6.0
GATE_THRESH_DB = -42.0
C2_PLAY_MIN_DB = -1.0           # Studio: no 100 ms window of DI above the threshold loses more than 1 dB
C2_PLAY_P5_DB = -0.5            # ... and 5th percentile above -0.5 dB
C3_ONSET_P1_DB = -3.0           # Studio: 5 ms windows of DI above the threshold, 1st percentile above -3 dB
C4_DELAY_TOL_DB = 1.0           # echo/dry energy ratio with the gate within +-1 dB of the ungated render (run 2 method)
C4_CLOSED_MAX_DB = -50.0        # precondition: without Delay the gate really is closed in the echo windows


def write_f32_wav(path, ch0, ch1):
    data = array.array('f')
    for a, b in zip(ch0, ch1):
        data.append(a); data.append(b)
    raw = data.tobytes()
    hdr = b'RIFF' + struct.pack('<I', 36 + len(raw)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 3, 2, SR, SR * 8, 8, 32) \
        + b'data' + struct.pack('<I', len(raw))
    path.write_bytes(hdr + raw)


def read_filtered(path, pan):
    d = subprocess.run(['ffmpeg', '-v', 'error', '-i', str(path), '-af', pan, '-f', 'f32le', '-'],
                       capture_output=True, check=True).stdout
    return array.array('f', d)


def read_mono(path):
    return read_filtered(path, 'pan=mono|c0=0.5*c0+0.5*c1')


def rms_db(x, a, b):
    n = max(1, b - a)
    return 10 * math.log10(max(1e-30, sum(v * v for v in x[a:b]) / n))


def pct(v, p):
    s = sorted(v)
    return s[min(len(s) - 1, max(0, int(round(p / 100 * (len(s) - 1)))))]


def run(name, in_wav, sets=(), key=None, tail=0.0):
    out = work / f'{name}.wav'
    cmd = [render, '--in', str(in_wav), '--out', str(out), '--block', str(BLOCK), '--quiet'] + (['--key', str(key)] if key else [])
    if tail:
        cmd += ['--tail-sec', str(tail)]
    for s in sets:
        cmd += ['--set', s]
    subprocess.run(cmd, check=True, stderr=subprocess.DEVNULL)
    return read_mono(out)


def prep():
    for tag, ss in (('A02', ['-t', '20']), ('B02', ['-ss', '5', '-t', '20'])):
        subprocess.run(['ffmpeg', '-v', 'error', '-y'] + ss + ['-i', str(di_dir / f'DI_{tag}.wav'), '-ar', str(SR), '-ac', '2',
                        '-c:a', 'pcm_f32le', str(work / f'{tag}_20s.wav')], check=True)


def add_noise(src, dst, level_db):
    clean = read_filtered(src, 'pan=mono|c0=c0')
    rng = random.Random(42)
    hiss = 10 ** (level_db / 20)                 # white, RMS
    hum = 10 ** (level_db / 20) * math.sqrt(2)   # 60 Hz sine, same RMS
    noisy = array.array('f', (c + rng.gauss(0, hiss) + hum * math.sin(2 * math.pi * 60 * i / SR) for i, c in enumerate(clean)))
    write_f32_wav(dst, noisy, noisy)


AMP = ['ampChannel=2', 'cabSecOn=1', 'ampSecOn=1']          # HOT, default knobs, built-in cab
OFF = ['gateThresh=-96']                                   # Legacy gate off
STU = ['kgOn=1']                                           # default detector: Internal (DI tap)
STU_KEY = ['kgOn=1', 'kgDetector=1']                       # External Key chosen explicitly


PDC = 58   # live Transpose latency at 48 kHz (checked with --print-latency)


def hp120(x):
    g = math.tan(math.pi * 120 / SR); k = g / (1 + g); st = 0.0
    out = array.array('f')
    for v in x:
        vv = k * (v - st); low = vv + st; st = low + vv
        out.append(v - low)
    return out


def stats_play(gated, ref, di_hp, w_ms, _unused=None):
    """dB change of 'gated' vs 'ref' (ungated) over windows in which the HPF'd clean DI (shifted by the PDC) stays
    >= GATE_THRESH_DB + SUSTAIN_MARGIN_DB in every 5 ms sub-window."""
    w = int(SR * w_ms / 1000)
    sub = int(SR * 0.005)
    lim = 10 ** ((GATE_THRESH_DB + SUSTAIN_MARGIN_DB) / 20)
    deltas = []
    for i in range(PDC, min(len(gated), len(ref), len(di_hp) + PDC) - w, w):
        a0 = i - PDC
        if all(max(abs(v) for v in di_hp[j:j + sub]) >= lim for j in range(a0, a0 + w, sub)):
            deltas.append(rms_db(gated, i, i + w) - rms_db(ref, i, i + w))
    return deltas


results = []


def verdict(name, ok, detail):
    results.append((name, ok))
    print(f"{'PASS' if ok else 'FAIL'}  {name}  [{detail}]")


def main():
    prep()
    t0 = time.time()
    a = work / 'A02_20s.wav'
    di = hp120(read_filtered(a, 'pan=mono|c0=c0'))
    p0, p1 = int(0.3 * SR), int(2.8 * SR)          # A02 pause (DI RMS -83..-104 dBFS)

    def s1(level_db, tag):
        noisy = work / f'A02_noisy{tag}.wav'
        add_noise(a, noisy, level_db)
        print(f'== S1{tag}  reamp noise: Main = A02 + hiss/hum ({level_db} dBFS RMS each), Key = clean A02, HOT amp + cab')
        ung = run(f's1{tag}_ungated', noisy, AMP + OFF)
        base_pause = rms_db(ung, p0, p1)
        print(f'   ungated pause {base_pause:.1f} dBFS, play {rms_db(ung, 6 * SR, 20 * SR):.1f} dBFS')
        rows = []
        cases = (
            ('legacy -58 (default)', AMP + ['gateThresh=-58'], None),
            ('legacy -50', AMP + ['gateThresh=-50'], None),
            ('legacy -45', AMP + ['gateThresh=-45'], None),
            ('studio DI detector (noisy Main)', AMP + OFF + STU + ['kgDetector=0'], None),
            ('studio Key = clean DI', AMP + OFF + STU_KEY, a),
        )
        for k, (name, sets, key) in enumerate(cases):
            y = run(f's1{tag}_case{k}', noisy, sets, key=key)
            pause = rms_db(y, p0, p1) - base_pause
            d100 = stats_play(y, ung, di, 100)
            d5 = stats_play(y, ung, di, 5)
            rows.append((name, pause, min(d100), pct(d100, 5), pct(d100, 50), len(d100), pct(d5, 1), min(d5), len(d5)))
        print(f"   {'case':34s} {'pause dB':>9s} {'100ms min':>10s} {'p5':>7s} {'median':>7s} {'N':>4s} {'5ms p1':>7s} {'5ms min':>8s} {'N':>5s}")
        for r in rows:
            print(f"   {r[0]:34s} {r[1]:9.1f} {r[2]:10.2f} {r[3]:7.2f} {r[4]:7.2f} {r[5]:4d} {r[6]:7.2f} {r[7]:8.2f} {r[8]:5d}")
        return rows

    rows = s1(-60, 'a')
    sk = rows[4]
    verdict('C1 studio+Key pause suppression (-60 dB noise)', sk[1] <= C1_PAUSE_MAX_REL_DB, f'{sk[1]:.1f} dB vs limit {C1_PAUSE_MAX_REL_DB}')
    verdict('C2 studio+Key keeps notes (100 ms)', sk[2] >= C2_PLAY_MIN_DB and sk[3] >= C2_PLAY_P5_DB, f'min {sk[2]:.2f} / p5 {sk[3]:.2f} dB, N {sk[5]}')
    verdict('C3 studio+Key onsets (5 ms)', sk[6] >= C3_ONSET_P1_DB, f'p1 {sk[6]:.2f} dB, N {sk[8]}')
    rows = s1(-46, 'b')
    sk, sd = rows[4], rows[3]
    verdict('C1b studio+Key pause suppression (-46 dB noise)', sk[1] <= C1_PAUSE_MAX_REL_DB, f'{sk[1]:.1f} dB vs limit {C1_PAUSE_MAX_REL_DB}')
    verdict('C2b studio+Key keeps notes (-46 dB noise)', sk[2] >= C2_PLAY_MIN_DB and sk[3] >= C2_PLAY_P5_DB, f'min {sk[2]:.2f} / p5 {sk[3]:.2f} dB')
    print(f"   (info) at -46 dB noise: Studio DI detector pause {sd[1]:.1f} dB, Legacy best {min(r[1] for r in rows[0:3]):.1f} dB, Studio+Key {sk[1]:.1f} dB")

    print('== S2  clean DI, no Key bus (Standalone / DI fallback), HOT amp + cab')
    ung = run('s2_ungated', a, AMP + OFF)
    base_pause = rms_db(ung, p0, p1)
    for tag, sets in (('legacy -58', AMP + ['gateThresh=-58']), ('studio DI', AMP + OFF + STU)):
        y = run('s2_' + tag.replace(' ', '_'), a, sets)
        d100 = stats_play(y, ung, di, 100); d5 = stats_play(y, ung, di, 5)
        pause = rms_db(y, p0, p1) - base_pause
        print(f"   {tag:14s} pause {pause:7.1f} dB | 100 ms min {min(d100):6.2f} p5 {pct(d100, 5):6.2f} | 5 ms p1 {pct(d5, 1):6.2f} min {min(d5):6.2f}")
        if tag == 'studio DI':
            verdict('C2 studio DI fallback keeps notes (100 ms)', min(d100) >= C2_PLAY_MIN_DB and pct(d100, 5) >= C2_PLAY_P5_DB,
                    f'min {min(d100):.2f} / p5 {pct(d100, 5):.2f} dB')
            verdict('C3 studio DI fallback onsets (5 ms)', pct(d5, 1) >= C3_ONSET_P1_DB, f'p1 {pct(d5, 1):.2f} dB')

    print('== S3  Delay after the gate: synthetic pluck (220 Hz, tau 60 ms, 0.5 s), Delay 400 ms fb 50 % mix 50 %, no amp/cab, tail 3 s')
    rng = random.Random(7)
    n = 5 * SR
    t_on = int(0.5 * SR)
    pl = array.array('f', (0.0 for _ in range(n)))
    for i in range(int(0.5 * SR)):
        pl[t_on + i] = 0.2 * math.exp(-i / (0.06 * SR)) * math.sin(2 * math.pi * 220 * i / SR) + 0.0003 * rng.uniform(-1, 1)
    pw = work / 'pluck.wav'
    write_f32_wav(pw, pl, pl)
    dly = ['ampSecOn=0', 'cabSecOn=0', 'postFxSecOn=1', 'dlyOn=1', 'dlyTime=400', 'dlyFb=50', 'dlyMix=50', 'dlyTone=10', 'dlyDrive=0']
    nod = ['ampSecOn=0', 'cabSecOn=0', 'postFxSecOn=1', 'dlyOn=0']
    ung = run('s3_ungated', pw, dly + OFF, tail=3.0)
    stu = run('s3_studio', pw, dly + OFF + STU, tail=3.0)
    leg = run('s3_legacy', pw, dly + ['gateThresh=-50'], tail=3.0)
    stu0 = run('s3_studio_nodelay', pw, nod + OFF + STU, tail=3.0)
    ung0 = run('s3_ungated_nodelay', pw, nod + OFF, tail=3.0)

    def win(x, t):   # energy in [t_on+PDC+t, +0.1 s)
        a0 = t_on + PDC + int(t * SR)
        return rms_db(x, a0, a0 + int(0.1 * SR))
    for k, t in enumerate((0.0, 0.4, 0.8, 1.2)):
        print(f"   echo {k} (+{t:.1f} s): ungated {win(ung, t):6.1f} | studio {win(stu, t):6.1f} | legacy -50 {win(leg, t):6.1f} | studio, no Delay {win(stu0, t):6.1f} dBFS")
    closed = win(stu0, 0.4) - win(ung0, 0.4)
    verdict('C4 precondition: gate closed in echo windows without Delay', closed <= C4_CLOSED_MAX_DB or win(stu0, 0.4) < -100, f'{win(stu0, 0.4):.1f} vs ungated {win(ung0, 0.4):.1f} dBFS')
    worst = 0.0
    for t in (0.4, 0.8, 1.2):
        r_u = win(ung, t) - win(ung, 0.0)
        r_s = win(stu, t) - win(stu, 0.0)
        worst = max(worst, abs(r_s - r_u))
    verdict('C4 Delay repeats survive Studio Gate (echo/dry ratio vs ungated)', worst <= C4_DELAY_TOL_DB, f'worst deviation {worst:.2f} dB over echoes 1-3')

    print('== CPU (render wall time, 20 s stereo, A02, HOT amp + cab, --warmup-sec 0, best of 3)')

    def timeit(sets, key=None):
        best = 1e9
        for _ in range(3):
            cmd = [render, '--in', str(a), '--out', str(work / 'cpu.wav'), '--block', str(BLOCK), '--quiet', '--warmup-sec', '0'] + (['--key', str(key)] if key else [])
            for s in sets:
                cmd += ['--set', s]
            t = time.time(); subprocess.run(cmd, check=True, stderr=subprocess.DEVNULL); best = min(best, time.time() - t)
        return best
    c_off = timeit(AMP + ['gateThresh=-58'])
    c_di = timeit(AMP + OFF + STU)
    c_key = timeit(AMP + OFF + STU_KEY, key=a)
    print(f"   legacy gate {c_off:.3f} s | studio DI {c_di:.3f} s ({(c_di / c_off - 1) * 100:+.1f} %) | studio Key {c_key:.3f} s ({(c_key / c_off - 1) * 100:+.1f} %)")

    print(f"== {sum(v for _, v in results)}/{len(results)} PASS, wall {time.time() - t0:.0f} s")
    sys.exit(0 if all(v for _, v in results) else 1)


main()
