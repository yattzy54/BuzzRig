#!/usr/bin/env python3
"""Разделение Amp и Cab на музыке: эффект-часть Gojira (goj_fx_*) → НАШ усилитель (Cab выкл.) → IR кабинета.
IR: (a) наш пресет (рендер S1), (b) Gojira Dynamic 57 pos 0.3 того же типа (s3_micL_<amp>_dynamic57, импульс −18 dBFS).
Сравнение с полной цепочкой Gojira (LUFS-выравнивание, 1/3 окт.). Если (b) ≈ 0 на низе — виноват кабинет, иначе усилитель.
usage: split_ampcab.py BIN WORKDIR [--set id=v ...]"""
import sys
from pathlib import Path
import numpy as np, soundfile as sf
from scipy.signal import fftconvolve

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'ab-verification'))
import chains_ab as C  # noqa: E402

BIN, W = Path(sys.argv[1]), Path(sys.argv[2]); W.mkdir(parents=True, exist_ok=True)
EXTRA = sys.argv[3:]
C.BIN = BIN
RAW = C.REF
SYN = C.G / 'v2/inputs/synthetic'
TH = [63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000]
SHOW = (63, 80, 100, 125, 160, 200, 250, 500, 1000, 2000, 4000)


def spec(x):
    f = np.fft.rfftfreq(8192, 1 / C.SR); acc = np.zeros(len(f)); n = 0; w = np.hanning(8192)
    for i in range(0, len(x) - 8192, 4096):
        acc += np.abs(np.fft.rfft(x[i:i + 8192] * w)) ** 2; n += 1
    acc /= max(n, 1)
    return np.array([10 * np.log10(acc[(f >= b * 2 ** (-1 / 6)) & (f < b * 2 ** (1 / 6))].sum() + 1e-30) for b in TH])


def cmp(name, ref, cand):
    k, _ = C.lag_ms(ref, cand); cand = C.shift(cand, k)
    n = min(len(ref), len(cand)); ref, cand = ref[:n], cand[:n]
    lr, lc = C.lufs(ref), C.lufs(cand); g = 10 ** (-(lc - lr) / 20)
    d = spec(cand.mean(1) * g) - spec(ref.mean(1))
    print(f'  {name:34s} ΔLUFS {lc - lr:+6.2f} | ' + ' '.join(f'{b}:{v:+5.1f}' for b, v in zip(TH, d) if b in SHOW), flush=True)


def ir_gojira(amp):
    x, _ = sf.read(str(RAW / f's3_micL_{amp}_dynamic57.wav'), always_2d=True)
    return x[48000 - 16: 48000 + 24000, 0] / 10 ** (-18 / 20)


def ir_ours(preset):
    out = W / f'ir_{preset}.wav'
    C.br(SYN / 'S1.wav', out, dict(cabSecOn=1, cabAOn=1, cabBOn=0, cabAMicPos=0.3, cabAMicDist=0, cabALevel=0, cabAPan=0, cabAPhase=0,
                                    ampCabLink=0), ['--cab-preset', f'A={preset}'])
    x, _ = sf.read(str(out), always_2d=True); out.unlink()
    return x[48000 - 16: 48000 + 24000, 0] / 10 ** (-18 / 20)


AMPS = {0: 'cln', 1: 'rst', 2: 'hot'}
for c in C.load_cases():
    if c['chain'] not in ('pedal', 'low_rhythm', 'wide_rhythm'):
        continue
    tag = f"{c['chain']}_{c['input']}"
    ref = C.load(c['ref_full'])
    _, amp = C.split(dict(c['ours']))
    ch = int(amp['ampChannel'])
    gfx = C.REA / f'goj_fx_{tag}.wav'
    tmp = W / 'in.wav'; out = W / 'amp.wav'
    sf.write(tmp, C.load(gfx).astype(np.float32), C.SR, subtype='FLOAT')
    C.br(tmp, out, dict(C.fixed_path_params(amp), cabSecOn=0), EXTRA)
    y = C.load(out); tmp.unlink(); out.unlink()
    print(tag)
    for nm, ir in ((f'our amp ⊗ Gojira {AMPS[ch]} D57', ir_gojira(AMPS[ch])), (f'our amp ⊗ our preset {ch}', ir_ours(ch)),
                   ('our amp ⊗ our preset 2', ir_ours(2))):
        z = np.stack([fftconvolve(y[:, i], ir)[:len(y)] for i in range(2)], 1)
        cmp(nm, ref, z)
