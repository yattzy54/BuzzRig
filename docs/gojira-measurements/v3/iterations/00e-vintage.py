#!/usr/bin/env python3
"""M2 Vintage/Modern capture. Run from repository root with numpy; output directory must be new."""
import csv
import importlib.util
import math
from pathlib import Path
import subprocess
import sys
import time

import numpy as np

spec = importlib.util.spec_from_file_location('capture', Path(__file__).with_name('00e-rabea-capture.py'))
base = importlib.util.module_from_spec(spec)
spec.loader.exec_module(base)
DI = Path('docs/archive/v2/ab-verification/work/in/DI_A01.wav')


def rms(x):
    return np.sqrt(np.mean(x*x))


def db(x):
    return base.db(float(x))


def probe(sr, path, linear=False):
    segments = []
    parts = [np.zeros(2*sr)]
    parts[0][int(1.7*sr)] = .5
    def tone(name, freqs, level):
        n = round(.25*sr)
        t = np.arange(n)/sr
        x = sum(np.sin(2*np.pi*f*t) for f in freqs) * 10**(level/20)
        fade = round(.005*sr)
        x[:fade] *= np.linspace(0, 1, fade)
        x[-fade:] *= np.linspace(1, 0, fade)
        start = sum(map(len, parts))
        segments.append((name, start, n, freqs, level))
        parts.append(x)
    for level in ((-84,-72,-60) if linear else (-60,-48,-36,-30,-24,-18,-12,-6)):
        tone(f'200_{level}', [200], level)
    for f in (50,60,100,180,400,1000,3000,6000,10000):
        if linear:
            parts.append(np.zeros(sr//4))
        tone(f'response_{f}', [f], -90 if linear else -66)
    tone('1k_control', [1000], -24)
    tone('imd', [700,900], -24)
    tone('hf', [7310], -12)
    if linear:
        for f in (51.913,55,61.735):
            for level in (-30,-18):
                parts.append(np.zeros(sr//4))
                t = np.arange(round(.3*sr))/sr
                x = sum(np.sin(2*np.pi*k*f*t)/k for k in range(1,9))
                x *= np.minimum(t/.002,1)*np.exp(-t/.09)
                x *= 10**(level/20)/np.max(abs(x))
                x[-240:] *= np.linspace(1,0,240)
                segments.append((f'pluck_{f}_{level}',sum(map(len,parts)),len(x),[],level))
                parts.append(x)
    if sr == 48000 and not linear and not DI.exists():
        print(f'DI NOT CHECKED: missing {DI}', flush=True)
    if sr == 48000 and DI.exists() and not linear:
        d_sr, left, _, _ = base.read_wav(DI)
        assert d_sr == sr
        n = 2*sr
        blocks = left[:len(left)//n*n].reshape(-1,n)
        idx = int(np.argmax(np.mean(blocks**2, axis=1)))
        print(f'DI {base.sha256_file(DI)} source window {2*idx}..{2*idx+2}s', flush=True)
        x = blocks[idx].copy()
        x[:240] *= np.linspace(0,1,240)
        x[-240:] *= np.linspace(1,0,240)
        segments.append(('di',sum(map(len,parts)),n,[],0))
        parts.append(x)
    parts.append(np.zeros(sr//2))
    x = np.concatenate(parts)
    base.write_wav_f32(path,x,x,sr)
    return x, segments


def metrics(x, y, sr, segment):
    name, start, n, freqs, level = segment
    if freqs:
        start += round(.10*sr)
        n = round(.10*sr)
    a, b = x[start:start+n], y[start:start+n]
    result = dict(segment=name, start_s=start/sr, input_rms_db=db(rms(a)),
                  output_rms_db=db(rms(b)), peak_db=db(np.max(abs(b))), dc=float(np.mean(b)))
    if name.startswith('pluck_'):
        for begin,end in ((0,.02),(.02,.1),(.1,.3)):
            i,j = round(begin*sr),round(end*sr)
            result[f'input_rms_{begin}_{end}'] = db(rms(a[i:j]))
            result[f'output_rms_{begin}_{end}'] = db(rms(b[i:j]))
    if not freqs:
        return result
    spectrum = abs(np.fft.rfft(b-b.mean()))*2/n
    def line(f):
        return spectrum[round(f*n/sr)]
    fund = max(line(f) for f in freqs)
    result['fund_gain_db'] = db(fund)-level
    if len(freqs)==1:
        f = freqs[0]
        harmonics = [line(k*f) for k in range(2,10) if k*f<sr/2]
        for k, h in enumerate(harmonics,2):
            result[f'h{k}_dbc'] = db(h/max(fund,1e-12))
        result['thd_db'] = db(np.linalg.norm(harmonics)/max(fund,1e-12))
        residual = spectrum.copy()
        for k in range(1,math.ceil(sr/(2*f))):
            residual[round(k*f*n/sr)] = 0
        result['nonharmonic_dbc'] = db(np.linalg.norm(residual)/max(fund,1e-12))
    else:
        for f in (200,500,1100,1600,2300,2500):
            result[f'imd_{f}_dbc'] = db(line(f)/max(fund,1e-12))
    return result


def inspect_existing(work):
    """Report noise, absolute peak, stereo agreement and HF residual lines from retained WAVs."""
    with (work/'metrics.csv').open() as f:
        rows = list(csv.DictReader(f))
    for row in rows:
        if row['segment'] != 'hf':
            continue
        sr = int(row['sr'])
        name = row['case']
        _, left, right, _ = base.read_wav(work/f'{sr}_{name}.wav')
        silence = left[round(1.5*sr):round(1.65*sr)]
        start = round(float(row['start_s'])*sr)
        n = round(.1*sr)
        signal = left[start:start+n]
        spectrum = abs(np.fft.rfft(signal-signal.mean()))*2/n
        fundamental = spectrum[731]
        spectrum[0] = 0
        for k in range(1, math.ceil(sr/(2*7310))):
            spectrum[k*731] = 0
        indices = np.argsort(spectrum)[-5:][::-1]
        peaks = [(int(k*10),round(db(spectrum[k]/fundamental),2)) for k in indices] if fundamental>1e-10 else []
        print(f'{sr} {name:10s} silence={db(rms(silence)):.2f} dBFS DC={silence.mean():g} '
              f'peak={db(np.max(abs(left))):.2f} dBFS LRdiff={np.max(abs(left-right)):g} '
              f'HF residual (Hz,dBc)={peaks}')


def main():
    work = Path(sys.argv[1]).resolve()
    if "--inspect" in sys.argv[2:]:
        inspect_existing(work)
        return 0
    work.mkdir(parents=True,exist_ok=False)
    linear = "--linear" in sys.argv[2:]
    mode = 1 if "--modern" in sys.argv[2:] else 0
    rows = []
    fail = False
    for sr in ((48000,) if linear else (48000,44100,96000)):
        source = work/f'probe_{sr}.wav'
        x, segments = probe(sr,source,linear)
        print(f'INPUT {sr} SHA256={base.sha256_file(source)}',flush=True)
        base.SR, base.DUR_SEC = sr,len(x)/sr
        cases = [('off',{73:0}),('center',{73:1}),('repeat',{73:1})]
        if sr==48000 and not linear:
            cases += [(f'{name}{p}',{73:1,pid:p/100}) for name,pid in
                      [('fuzz',68),('bass',71),('treble',72),('level',69)] for p in (0,25,75,100)]
        center = None
        for name, changes in cases:
            path = work/f'{sr}_{name}.wav'
            rpp = path.with_suffix('.rpp')
            rpp.write_text(base.make_rpp(source,path,False,{55:1,70:mode,**changes}))
            start = time.monotonic()
            run = subprocess.run([base.REAPER_BIN,'-newinst','-nosplash','-renderproject',str(rpp)],capture_output=True,timeout=90)
            if run.returncode or not path.exists():
                raise RuntimeError(f'{name}: {run.returncode} {run.stderr!r}')
            rate,y,right,fmt = base.read_wav(path)
            if rate!=sr or len(y)!=len(x) or not np.isfinite(y).all() or not np.isfinite(right).all():
                raise RuntimeError(f'Invalid render {name}: {fmt}, samples={len(y)} expected={len(x)}')
            result = [metrics(x,y,sr,s) for s in segments]
            for row in result:
                rows.append(dict(sr=sr,case=name,**row))
            ctrl = next(r for r in result if r['segment']=='1k_control')
            verdict = 'INFO'
            if name=='off':
                i = int(1.7*sr)
                lag = np.argmax(abs(y[i-200:i+200]))-200
                ok = abs(lag)<=1 and abs(ctrl['fund_gain_db'])<=.1
                verdict=f'{"PASS" if ok else "FAIL"} offset={lag}'
                fail |= not ok
            elif name=='center':
                center = y
                ok = ctrl['output_rms_db']>-100
                verdict='PASS' if ok else 'FAIL'
                fail |= not ok
            elif name=='repeat':
                diff = np.max(abs(y[int(1.5*sr):]-center[int(1.5*sr):]))
                ok = diff<=1e-5
                verdict=f'{"PASS" if ok else "FAIL"} maxDiff={diff:.3g}'
                fail |= not ok
            print(f'{sr} {name} {verdict} gain1k={ctrl["fund_gain_db"]:+.3f} dB wall={time.monotonic()-start:.2f}s',flush=True)
            fields = list(dict.fromkeys(k for row in rows for k in row))
            with (work/'metrics.csv').open('w',newline='') as f:
                writer=csv.DictWriter(f,fieldnames=fields)
                writer.writeheader(); writer.writerows(rows)
    return int(fail)


if __name__=='__main__':
    sys.exit(main())
