#!/usr/bin/env python3
"""11-cln / 11-rust · вклад Amp, Cab и эффектов против Archetype Gojira X (AU, офлайн-хост 11-cln-auhost.mm, без REAPER).
usage: 11-cln-chain.py {cln|rst} WORKDIR --render BUZZRIG_RENDER --host AUHOST --archive DOCS_ARCHIVE [--keep] [--jobs 5] [--our-rate 48000]
--our-rate: частота рендера BuzzRig (11-cln-cab); вход и выход передискретизируются, эталон остаётся на 48 кГц.
Окружение: numpy, scipy, soundfile, pyloudnorm, ffmpeg. Архив только читается; WAV и CSV пишутся в WORKDIR."""
import argparse, csv, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import numpy as np, soundfile as sf
from scipy.signal import resample_poly
sys.dont_write_bytecode = True

ap = argparse.ArgumentParser()
ap.add_argument('mode', choices=['cln', 'rst']); ap.add_argument('work', type=Path)
ap.add_argument('--render', type=Path, required=True); ap.add_argument('--host', type=Path, required=True)
ap.add_argument('--archive', type=Path, required=True); ap.add_argument('--keep', action='store_true')
ap.add_argument('--jobs', type=int, default=5); ap.add_argument('--our-rate', type=int, default=48000)
a = ap.parse_args()
W = a.work.resolve(); W.mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(a.archive / 'v2/ab-verification'))
import chains_ab as C  # noqa: E402
C.BIN = a.render.resolve()
SR = 48000
TH = [63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000]
JUDGE = [b for b in TH if 80 <= b <= 6300]
OFF = [2, 5, 7, 8, 12, 16, 17, 21, 25, 27, 32, 57, 83, 120, 121, 132]
PRE, POST = (7, 8, 16, 21, 27), (120, 121, 132)
SAVED = {('cln', 'A03'): 'chain_clean_stereo_A03', ('cln', 'B02'): 's4_chain_clean_stereo_B02',
         ('rst', 'A04'): 's5_chain_pedal_wow_pass_A04', ('rst', 'B02'): 's5_chain_pedal_wow_pass_B02'}

base = {}
for line in (a.archive / 'parameters.tsv').read_text().splitlines()[1:]:
    c = line.split('\t')
    if int(c[0]) < 138:                       # 138+ добавляет REAPER
        base[int(c[0])] = [c[1], float(c[2])]
for i in OFF: base[i][1] = 0
for i in (0, 1, 4): base[i][1] = .5


def goj(tag, x, params, auto=''):
    """x: моно float64 -> стерео; params: нормированные значения поверх базы."""
    st = {i: v[1] for i, v in base.items()}; st.update(params)
    t = W / f'{tag}.tsv'
    t.write_text(''.join(f'{i}\t{base[i][0]}\t{st[i]:.9g}\n' for i in sorted(st)) +
                 (f"auto\t{auto.split('|')[0]}\t{';'.join(','.join(p.split(',')[:2]) for p in auto.split('|', 1)[1].split(';'))}\n" if auto else ''))
    r = subprocess.run([str(a.host.resolve()), str(t), '1'], input=x.astype('<f4').tobytes(), capture_output=True, timeout=600)
    if r.returncode: raise RuntimeError(f'{tag}: {r.stderr.decode()[-300:]}')
    t.unlink()
    return np.frombuffer(r.stdout, '<f4').reshape(-1, 2).astype(np.float64)


def ours(tag, x, params, extra=()):
    i, o = W / f'{tag}.in.wav', W / f'{tag}.wav'
    if a.our_rate != SR: x = resample_poly(x, a.our_rate, SR, axis=0)
    sf.write(i, x.astype(np.float32), a.our_rate, subtype='FLOAT'); C.br(i, o, params, extra)
    if a.our_rate == SR: y = C.load(o)
    else:
        y, r = sf.read(str(o), always_2d=True); assert r == a.our_rate
        y = resample_poly(y[:, :2], SR, r, axis=0)
    i.unlink(); o.unlink()
    return y


def spec(x):
    m = x.mean(1); f = np.fft.rfftfreq(8192, 1 / SR); w = np.hanning(8192); acc = np.zeros(len(f)); n = 0
    for i in range(0, len(m) - 8192, 4096): acc += np.abs(np.fft.rfft(m[i:i + 8192] * w)) ** 2; n += 1
    return np.array([10 * np.log10(acc[(f >= b * 2 ** (-1 / 6)) & (f < b * 2 ** (1 / 6))].sum() / n + 1e-30) for b in TH])


def delta(ref, cand):
    k, _ = C.lag_ms(ref, cand); cand = C.shift(cand, k); n = min(len(ref), len(cand)); ref, cand = ref[:n], cand[:n]
    dl = C.lufs(cand) - C.lufs(ref)
    return dl, spec(cand) - dl - spec(ref)


def load_di(name):
    if name == 'A05':                         # нет в work/in: берётся исходник из списка DI архива
        for l in (a.archive / 'v2/runs/2026-12-19-v2/di-items.tsv').read_text().splitlines():
            if '\tA05 -' in l: src = l.split('\t')[2]
        r = subprocess.run(['ffmpeg', '-v', 'error', '-i', src, '-ar', str(SR), '-af', 'pan=mono|c0=c0', '-f', 'f32le', '-'], capture_output=True, check=True)
        return np.frombuffer(r.stdout, '<f4').astype(np.float64)
    return C.load(a.archive / f'v2/ab-verification/work/in/DI_{name}.wav')[:, 0]


chain = {'cln': 'clean_stereo', 'rst': 'pedal'}[a.mode]
DIS = {'cln': ['A03', 'B02', 'A05'], 'rst': ['A04', 'B01', 'B02']}[a.mode]
case = next(c for c in C.load_cases() if c['chain'] == chain)
GP, AUTO = case['gojira_params'], case['automation']
if a.mode == 'rst':                           # огибающая WOW stage5 (pass)
    AUTO = '9|0,0,0;4,0,0;6,1,0;10,1,0;12,0,0;20,0,0;22,1,0;26,1,0;28,0,0'
OFX, OAMP = C.split(dict(case['ours']))
OAMP = C.fixed_path_params(OAMP); OAUTO = ['--automate-env', C.R._wa_env_arg(AUTO)] if AUTO else []
G = lambda amp, cab, fx: {**GP, 32: amp, 57: cab, **({} if fx else {i: 0 for i in PRE + POST})}


def run(di):
    t = f'{a.mode}_{di}'; x = load_di(di); r = {}
    g_ac = goj(t + 'g1', x, G(1, 1, 0)); g_a = goj(t + 'g2', x, G(1, 0, 0)); g_c = goj(t + 'g3', x, G(0, 1, 0))
    xs = np.stack([x, x], 1)
    o_a = ours(t + 'o2', xs, dict(OAMP, cabSecOn=0)); o_c = ours(t + 'o3', xs, dict(OAMP, ampSecOn=0)); o_ac = ours(t + 'o1', xs, OAMP)
    g_f = goj(t + 'g4', x, G(1, 1, 1), AUTO); o_f = ours(t + 'o4', xs, dict(case['ours']), OAUTO)
    r['Amp без Cab'] = delta(g_a, o_a); r['Cab без Amp'] = delta(g_c, o_c)
    r['наш Amp -> Cab Gojira'] = delta(g_ac, goj(t + 'x1', o_a[:, 0], G(0, 1, 0)))
    r['Amp Gojira -> наш Cab'] = delta(g_ac, ours(t + 'x2', g_a, dict(OAMP, ampSecOn=0)))
    r['Amp+Cab'] = delta(g_ac, o_ac)
    r['контроль: Amp Gojira -> Cab Gojira'] = delta(g_ac, goj(t + 'x3', g_a[:, 0], G(0, 1, 0)))
    if a.mode == 'rst':                       # те же подмены с входом WOW + DRT эталона
        fx = goj(t + 'f1', x, G(0, 0, 1), AUTO); fa = goj(t + 'f2', fx[:, 0], G(1, 0, 0))
        r['WOW+DRT без Amp/Cab'] = delta(fx, ours(t + 'f3', xs, OFX, OAUTO))
        o_fa = ours(t + 'f4', fx, dict(OAMP, cabSecOn=0)); r['Amp без Cab, вход WOW+DRT Gojira'] = delta(fa, o_fa)
        r['Amp+Cab, вход WOW+DRT Gojira'] = delta(g_f, ours(t + 'f5', fx, OAMP))
        r['наш Amp -> Cab Gojira, вход WOW+DRT Gojira'] = delta(g_f, goj(t + 'f6', o_fa[:, 0], G(0, 1, 0)))
        r['Amp Gojira -> наш Cab, вход WOW+DRT Gojira'] = delta(g_f, ours(t + 'f7', fa, dict(OAMP, ampSecOn=0)))
    r['вся цепь'] = delta(g_f, o_f)
    if (a.mode, di) in SAVED:
        r['эталон: свежий против 19.12'] = delta(C.load(C.REF / f'{SAVED[(a.mode, di)]}.wav'), g_f)
    if a.keep:
        for n, v in (('gojira_amp', g_a), ('buzzrig_amp', o_a), ('gojira_ampcab', g_ac), ('buzzrig_ampcab', o_ac), ('gojira_full', g_f), ('buzzrig_full', o_f)):
            sf.write(W / f'{t}_{n}.wav', v.astype(np.float32), SR, subtype='FLOAT')
    return di, r


with ThreadPoolExecutor(min(a.jobs, len(DIS))) as ex: res = list(ex.map(run, DIS))
J = [TH.index(b) for b in JUDGE]
with open(W / f'{a.mode}.csv', 'w', newline='') as f:
    w = csv.writer(f); w.writerow(['di', 'variant', 'd_lufs', 'rms_80_6300'] + TH)
    for di, r in res:
        print(f'== {di}\n{"":44s}  dLU   RMS ' + ' '.join(f'{b:>5}' for b in TH))
        for n, (dl, d) in r.items():
            rm = float(np.sqrt(np.mean(d[J] ** 2)))
            w.writerow([di, n, f'{dl:.2f}', f'{rm:.2f}'] + [f'{v:.2f}' for v in d])
            print(f'{n:44s} {dl:+5.2f} {rm:5.2f} ' + ' '.join(f'{v:+5.1f}' for v in d))
