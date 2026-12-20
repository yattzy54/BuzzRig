#!/usr/bin/env python3
"""«Педаль» (WOW Octave + DRT → RST → Cab): поблочная локализация потери низа против Gojira X V2. Read-only для V2.

usage: stages.py BIN WORKDIR [amp|cab|drt|wow|fx|all] [--set id=v ...]
  amp : S2_-18 тоны 41–3520 Гц, усилитель без кабинета (CLN/RST/HOT), эталон s3_*_knob(40|48|56)_0.25 +10 dB (закон Output)
  cab : S1 импульс, 1/3 окт. 40–8000 Гц, наши пресеты 0..3 против Dynamic 57 cln/rst/hot (pos 0.3, dist 0)
  drt : DI A04..A06 через DRT 50/50/50 против drt_mid_A0x (1/3 окт., уровень)
  wow : DI A04/B02 через WOW Octave (проход педали, огибающая s5) против s5_wow_pass_*
  fx  : WOW+DRT (эффект-часть «Педали») против goj_fx_pedal_* (REAPER-рендер Gojira без Amp/Cab)
  amp_s3: S3 (амп RST/HOT без кабинета) и S3 Amp+Cab против amp_1_gain_0.5 / amp_cab_1_central
"""
import csv, subprocess, sys
from pathlib import Path
import numpy as np, soundfile as sf

G = Path(__file__).resolve().parents[2]
RUN = G / 'v2/runs/2026-12-19-v2'
RAW = RUN / 'raw/reference'
SYN = G / 'v2/inputs/synthetic'
AB = G / 'v2/ab-verification'
SR = 48000
BIN, W = sys.argv[1], Path(sys.argv[2]); W.mkdir(parents=True, exist_ok=True)
WHAT = sys.argv[3] if len(sys.argv) > 3 else 'all'
EXTRA = sys.argv[4:]
law = lambda x: -60 + 72 * x ** (1 / 3.8)
TH = [40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000]
PEDAL_ENV = '9|0,0,0;4,0,0;6,1,0;10,1,0;12,0,0;20,0,0;22,1,0;26,1,0;28,0,0'


def rd(p, ch=0):
    x, sr = sf.read(str(p), always_2d=True); assert sr == SR, p
    return x[:, ch] if ch is not None else x


def db(v):
    return 20 * np.log10(v + 1e-12)


def render(inp, out, sets, extra=()):
    cmd = [BIN, '--in', str(inp), '--out', str(out), '--all-off', '--compensate-latency', '--quiet']
    for k, v in sets.items():
        cmd += ['--set', f'{k}={v:g}']
    cmd += list(extra) + EXTRA
    subprocess.run(cmd, check=True, capture_output=True)
    return rd(out)


def third(x, n=8192):
    f = np.fft.rfftfreq(n, 1 / SR); acc = np.zeros(len(f)); k = 0; w = np.hanning(n)
    for i in range(0, len(x) - n, n // 2):
        acc += np.abs(np.fft.rfft(x[i:i + n] * w)) ** 2; k += 1
    acc /= max(k, 1)
    return np.array([10 * np.log10(acc[(f >= b * 2 ** (-1 / 6)) & (f < b * 2 ** (1 / 6))].sum() + 1e-30) for b in TH])


def segs(inp):
    return [(int(r['start_sample']), int(r['end_sample']), r['description']) for r in csv.DictReader(open(SYN / 'segments.csv'))
            if r['input'] == inp and r['description'].startswith('[')]


def tone_lvls(x, inp):
    """per tone: fundamental dBFS (projection), total RMS dBFS (middle 1 s)."""
    out = []
    for a, b, d in segs(inp):
        f0 = float(d[1:d.index(']')]); m = (a + b) // 2; y = x[m - SR // 2: m + SR // 2]
        t = np.arange(len(y)) / SR
        c = 2 * abs(np.mean(y * np.exp(-2j * np.pi * f0 * t)))
        out.append((d, f0, db(c / np.sqrt(2)), db(np.sqrt(np.mean(y ** 2)))))
    return out


def envelope(n):
    pts = [tuple(map(float, p.split(',')[:2])) for p in PEDAL_ENV.split('|', 1)[1].split(';')]
    t = np.arange(n) / SR
    return np.interp(t, [p[0] for p in pts], [p[1] for p in pts])


def lag(a, b, m=SR // 50):
    n = min(len(a), len(b), 20 * SR)
    c = np.correlate(b[:n], a[:n][m:n - m], 'valid')  # b shifted
    return int(np.argmax(np.abs(c))) - m


def align(ref, cand):
    from scipy.signal import fftconvolve
    n = min(len(ref), len(cand), 30 * SR)
    c = fftconvolve(cand[:n], ref[:n][::-1], 'full'); mid = n - 1; m = SR // 50
    k = int(np.argmax(np.abs(c[mid - m: mid + m + 1]))) - m
    cand = cand[k:] if k >= 0 else np.concatenate([np.zeros(-k), cand])
    n = min(len(ref), len(cand))
    return ref[:n], cand[:n], k


def spec_row(name, ref, cand, sel=(63, 80, 100, 125, 160, 200, 250, 500, 1000, 2000, 4000)):
    r, c = third(ref), third(cand)
    lvl = db(np.sqrt(np.mean(cand ** 2))) - db(np.sqrt(np.mean(ref ** 2)))
    d = c - r
    # spectrum after level match (RMS), as in chains: Δband − Δlevel
    dm = d - lvl
    print(f'{name:26s} ΔRMS {lvl:+6.2f} | ' + ' '.join(f'{b}:{v:+5.1f}' for b, v in zip(TH, dm) if b in sel))
    return lvl, dict(zip(TH, dm))


def amp():
    print('== AMP only, S2_-18 (Cab off), fundamental dBFS: ref(Output 0 dB) / ours / Δ ==')
    for name, ch, case in (('CLN', 0, 's3_cln_knob40'), ('RST', 1, 's3_rst_knob48'), ('HOT', 2, 's3_hot_knob56')):
        ref = rd(RAW / f'{case}_0.25.wav'); rl = tone_lvls(ref, 'S2_-18')
        o = render(SYN / 'S2_-18.wav', W / f'amp_{name}.wav', dict(ampSecOn=1, ampChannel=ch, ampGain=5, ampBass=5, ampMid=5, ampTreble=5,
                   ampPresence=5, ampDepth=5, ampMaster=5, ampBright=0, cabSecOn=0, eqSecOn=0))
        ol = tone_lvls(o, 'S2_-18')
        off = -law(.25)
        print(f'  {name}: ' + ' '.join(f'{f0:g}:{r[2] + off:6.1f}/{q[2]:6.1f}/{q[2] - r[2] - off:+5.1f}' for (d, f0, *_), r, q in zip(rl, rl, ol)))
        print(f'  {name} totalRMS Δ: ' + ' '.join(f'{r[1]:g}:{q[3] - r[3] - off:+5.1f}' for r, q in zip(rl, ol)))


def cab():
    print('== CAB only, S1 impulse, 1/3 oct (dB) relative to Dynamic 57 of the same Gojira amp ==')
    refs = {k: rd(RAW / f's3_micL_{k}_dynamic57.wav') for k in ('cln', 'rst', 'hot')}
    pad = lambda x: np.concatenate([x[48000 - 100: 48000 + 32768], np.zeros(8192)])
    spec = lambda x: third(pad(x), 8192) if False else np.array([0])
    def irspec(x):
        h = x[48000 - 64: 48000 - 64 + 16384]
        H = np.abs(np.fft.rfft(h, 65536)) ** 2; f = np.fft.rfftfreq(65536, 1 / SR)
        return np.array([10 * np.log10(H[(f >= b * 2 ** (-1 / 6)) & (f < b * 2 ** (1 / 6))].mean() + 1e-30) for b in TH])
    R = {k: irspec(v) for k, v in refs.items()}
    for k in R:
        print(f'  ref {k:3s} abs: ' + ' '.join(f'{b}:{v:6.1f}' for b, v in zip(TH, R[k]) if b <= 1000))
    for pr in range(4):
        y = render(SYN / 'S1.wav', W / f'cab_{pr}.wav', dict(cabSecOn=1, cabAOn=1, cabBOn=0, cabAMicPos=0.3, cabAMicDist=0, cabALevel=0,
                   cabAPan=0, cabAPhase=0, ampCabLink=0), ['--cab-preset', f'A={pr}'])
        s = irspec(y)
        for k in ('rst', 'hot'):
            print(f'  ours p{pr} − {k}: ' + ' '.join(f'{b}:{v:+5.1f}' for b, v in zip(TH, s - R[k]) if b <= 8000))


def drt():
    print('== DRT 50/50/50 on DI (drt_mid_A0x), spectrum after RMS match ==')
    for a in ('A04', 'A01', 'A05'):
        ref = rd(RAW / f'drt_mid_{a}.wav')
        di = AB / 'work/in' / f'DI_{a}.wav'
        if not di.exists():
            continue
        o = render(di, W / f'drt_{a}.wav', dict(preFxSecOn=1, drtOn=1, drtDist=5, drtLevel=5, drtFilter=5))
        r, c, k = align(ref, o)
        spec_row(f'DRT {a} (lag {k})', r, c)


def wow():
    print('== WOW Octave pass (s5_wow_pass), spectrum after RMS match ==')
    for a in ('A04', 'B02'):
        ref = rd(RAW / f's5_wow_pass_{a}.wav')
        di = AB / 'work/in' / f'DI_{a}.wav'
        y = [render(di, W / f'wow_{a}_{p}.wav', dict(pitchSecOn=1, wowOn=1, wowPedal=p, wowMix=100, wowMode=1)) for p in (0, 100)]
        n = min(len(y[0]), len(y[1])); e = envelope(n)
        o = (1 - e) * y[0][:n] + e * y[1][:n]
        r, c, k = align(ref, o)
        spec_row(f'WOW {a} (lag {k})', r, c)
        # only toe-down windows (pedal = 1): 6–10 s, 22–26 s
        idx = np.r_[6 * SR:10 * SR, 22 * SR:26 * SR]; idx = idx[idx < len(r)]
        spec_row(f'WOW {a} toe-down', r[idx], c[idx])
        idx = np.r_[0:4 * SR, 12 * SR:20 * SR]; idx = idx[idx < len(r)]
        spec_row(f'WOW {a} heel', r[idx], c[idx])


def fx():
    print('== WOW+DRT effect part vs goj_fx_pedal (REAPER, Gojira Amp/Cab off) ==')
    for a in ('A04', 'B02'):
        ref = rd(AB / 'work/reaper' / f'goj_fx_pedal_{a}.wav')
        di = AB / 'work/in' / f'DI_{a}.wav'
        y = [render(di, W / f'fx_{a}_{p}.wav', dict(pitchSecOn=1, wowOn=1, wowPedal=p, wowMix=100, wowMode=1, preFxSecOn=1, drtOn=1,
                                                      drtDist=4, drtLevel=5, drtFilter=5)) for p in (0, 100)]
        n = min(len(y[0]), len(y[1])); e = envelope(n)
        o = (1 - e) * y[0][:n] + e * y[1][:n]
        r, c, k = align(ref, o)
        spec_row(f'FX {a} (lag {k})', r, c)


def amp_s3():
    print('== S3 (110/220/1000 Hz levels) RST amp / amp+cab vs amp_1_gain_0.5 / amp_cab_1_central: fundamental Δ ==')
    base = dict(ampSecOn=1, ampChannel=1, ampGain=5, ampBass=5, ampMid=5, ampTreble=5, ampPresence=5, ampDepth=5, ampMaster=5, eqSecOn=0)
    for case, sets, extra in (('amp_1_gain_0.5', dict(base, cabSecOn=0), []),
                              ('amp_cab_1_central', dict(base, cabSecOn=1, cabAOn=1, cabBOn=0, cabAMicPos=0.3, cabAMicDist=0, cabALevel=0,
                                                         ampCabLink=0), []),
                              ('amp_cab_1_central', dict(base, cabSecOn=1, cabAOn=1, cabBOn=0, cabAMicPos=0.3, cabAMicDist=0, cabALevel=0,
                                                         ampCabLink=0), ['--cab-preset', 'A=1'])):
        ref = rd(RAW / f'{case}.wav'); o = render(SYN / 'S3.wav', W / f's3_{case}.wav', sets, extra)
        rl, ol = tone_lvls(ref, 'S3'), tone_lvls(o, 'S3')
        print(f'  {case} {extra} (ref/ours/Δ fundamental dBFS): ' + ' '.join(f'{r[0]}:{r[2]:.1f}/{q[2]:.1f}/{q[2] - r[2]:+.1f}'
              for r, q in zip(rl, ol) if '-18' in r[0] or '-36' in r[0] or '-6 ' in r[0]))


for name in (('amp', 'cab', 'drt', 'wow', 'fx', 'amp_s3') if WHAT == 'all' else WHAT.split(',')):
    globals()[name]()
