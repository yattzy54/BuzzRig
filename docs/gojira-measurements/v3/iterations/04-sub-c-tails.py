#!/usr/bin/env python3
"""04-sub-c-tails: measurement tails of 04-sub-c (CPU at other rates/blocks, mono, complex stereo, hot engine
switch, fixtures 00b). Measurements only; no DSP is changed.

Usage (repo root, NumPy/SciPy needed; the 00b scripts need only the standard library):
    python3 04-sub-c-tails.py BUILD_DIR BASE_RENDER RUN_DIR [a b c d e] > 04-sub-c-tails-results.txt
BUILD_DIR must contain buzzrig_render, buzzrig_chug_shell_test (--bench) and buzzrig_tails_probe (see
04-sub-c-tails-probe.cpp for the CMake lines). BASE_RENDER is a buzzrig_render built BEFORE 04-sub-c (6e94dd0) for
the 00b fixtures (baseline side of base/candidate). Inputs: docs/archive (local only).

Criteria fixed BEFORE the first run (engineering gates; they do not replace listening):
  A  CPU, full BuzzRig processor, DI A01 (47 s), all-off + Chug (Legacy / Advanced Sub 0 / Advanced Sub 100), block duration = N / SR.
     A1: median over runs of p99 call time < 70 % of the block duration for every configuration (M9 threshold of 04-sub-b).
     A3 (section a2): the per-block minimum over three identical runs (deterministic cost of a block) never exceeds the block duration.
     A2: no call longer than the block duration (max < 100 % of the block). The machine is shared and loaded; the load average
         is printed with every run and a FAIL of A2 with a visible load is a "not conclusive", not a DSP verdict.
  B  Mono (1 channel), BuzzRig and satellite shell, 48 kHz, blocks 64 and 512, Legacy / Advanced Sub 0, 50, 100:
     B1: no NaN/Inf. B2: reported latency identical mono vs stereo (before and after the run) and equal to the
     position of the output peak of a single-sample impulse at Chug 0 % / Sub 0 % (pure delay, exactly). B3: mono output equals the left channel of the stereo render
     (L=R) within 1e-7 FS. B4: BuzzRig mono (Advanced) equals the satellite mono fed with the input delayed by the
     BuzzRig front latency, within 1e-7 FS.
  C  Complex stereo through the BuzzRig shell (48 kHz, block 512, Chug 50 %, Tight, 0.5 s skipped), Stereo Input 0 and 1,
     engines Legacy / Advanced Sub 0, 50, 100 (+ Sub 100 Wide):
     C1: no NaN/Inf. C2: L=R input gives L=R output (<= 1e-7). C3: L=-R with Stereo Input 0 gives silence (peak <= 1e-6).
     C4: L=-R with Stereo Input 1: mid RMS at least 40 dB below side RMS. C5: single-channel input with Stereo Input 1: the
     silent channel stays silent (<= 1e-6). C6: different L/R (A01 / A04 -6 dB), Stereo Input 1, each Advanced setting vs
     Legacy: |delta of L-R level difference| <= 1.0 dB, |delta of mid/side ratio| <= 1.5 dB, |delta of L/R correlation| <= 0.10.
     C7: the Sub never cancels the sum: mid RMS (L=R and different L/R) and side RMS (L=-R) at Sub 100 % are not
     more than 0.5 dB below Sub 0 %.
  D  Hot engine switch Legacy<->Advanced (chugAdv_engine changed between blocks while playing), 48 kHz, blocks 64 and 512,
     Sub 0 and 100 %, up to 10 transitions per set, two sets (40 ms and 350 ms after a note appears at the output). The reference is
     the same render with the engine fixed. Per transition: step = largest |y[j]-y[j-1]| from the first sample b of the block with the
     new engine through the end of a dropout (entry and exit edge; the exit edge was added after the first run); natural = max |dy| of the outgoing reference within +-5 ms; click ratio = step / natural; gap = time until
     the error against the incoming reference stays below -50 dB of its local peak; dropout = samples from b with |y| < 1e-7
     while the incoming reference is above 1e-4.
     D1: click ratio <= 2.0 (6 dB above the natural maximum step) in every transition. D2: gap <= 10 ms. D3: dropout <= 8 samples.
  E  Registry and fixtures: E1 the 130 previous IDs unchanged and in order, new IDs only the known ones (neve* inserted mid-list
     at 9dfec69, kg* and chugAdv_* appended); E2 first 139 lines of --print-params keep the sha256 of the base of 04-sub-c
     (c4b2e436923fe6a8); E3 00b-od-drt, 00b-chug, 00b-v4, 00b-nam-cab, 00b-v4-nam-ir exit 0 with base = 6e94dd0 (before 04-sub-c) and
     candidate = HEAD (the archived v4 fixtures get the current OD/DRT law markers, see 00b-od-drt.py).
"""
import hashlib
import os
import re
import statistics
import subprocess
import sys
from pathlib import Path

import numpy as np
from scipy.io import wavfile

BUILD, BASE, RUN = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve()
SECTIONS = sys.argv[4:] or ['a', 'b', 'c', 'd', 'e']
RUN.mkdir(parents=True, exist_ok=True)
HERE = Path(__file__).resolve().parent
ARCH = Path('docs/archive/v2/ab-verification/work/in')
SR = 48000
verdicts = []


def verdict(name, ok, detail=''):
    verdicts.append((name, ok))
    print(f'  {"PASS" if ok else "FAIL"}  {name}' + (f'  [{detail}]' if detail else ''), flush=True)


def db(v):
    return 20 * np.log10(max(float(v), 1e-12))


def rms(x):
    return float(np.sqrt(np.mean(np.asarray(x, dtype=np.float64) ** 2))) if len(x) else 0.0


def read_di(name, seconds=None):
    sr, x = wavfile.read(ARCH / f'DI_{name}.wav')
    x = x.astype(np.float64) / (2 ** (8 * x.dtype.itemsize - 1)) if x.dtype.kind == 'i' else x.astype(np.float64)
    x = x if x.ndim == 1 else x[:, 0]
    assert sr == SR
    return x[: int(seconds * sr)] if seconds else x


def write(path, x, sr=SR):
    wavfile.write(path, sr, np.asarray(x, dtype=np.float32))


def read_wav(path):
    sr, x = wavfile.read(path)
    return sr, x.astype(np.float64)


def probe(shell, inp, out, block, sets=(), off=True, toggle=None, at=None):
    cmd = [str(BUILD / 'buzzrig_tails_probe'), '--shell', shell, '--in', str(inp), '--out', str(out), '--block', str(block)]
    if off and shell == 'buzz':
        cmd.append('--all-off')
    for s in sets:
        cmd += ['--set', s]
    if toggle:
        cmd += ['--toggle', toggle, '--at', ','.join(str(a) for a in at)]
    text = subprocess.run(cmd, capture_output=True, text=True, check=True).stdout
    info = dict(line.split('\t', 1) for line in text.splitlines() if '\t' in line)
    return info, read_wav(out)[1]


# ---------------------------------------------------------------- A: CPU
def section_a():
    print('\n===== A. CPU of the full processor (chug_shell_test --bench; DI A01, all other sections off) =====')
    src = ARCH / 'DI_A01.wav'
    from scipy.signal import resample_poly
    x = read_di('A01')
    ins = {48000: RUN / 'DI_A01_48k.wav', 44100: RUN / 'DI_A01_44k.wav', 96000: RUN / 'DI_A01_96k.wav'}
    write(ins[48000], x)
    write(ins[44100], resample_poly(x, 147, 160), 44100)
    write(ins[96000], resample_poly(x, 2, 1), 96000)
    pat = re.compile(r'rep\d (.+?)\s+mean ([\d.]+) us\s+p50 ([\d.]+)\s+p99 ([\d.]+)\s+max ([\d.]+) us')
    combos = [(48000, 64), (44100, 511), (44100, 1024), (96000, 511), (96000, 1024)]
    print('input DI A01 (first channel), 47 s; 44.1/96 kHz made with polyphase resampling (scipy resample_poly); 3 bench runs x 2 reps per cell')
    for chain in ('all-off', 'program 0 (no NAM)'):
        print(f'\n-- chain: {chain}')
        print(f'{"SR":>6} {"block":>5} {"block us":>9}  {"config":<20} {"mean us":>8} {"p50":>7} {"p99 us":>8} {"p99 %":>6} {"max us":>8} {"max %":>6}   load')
        for sr, block in combos:
            rows = {}
            loads = []
            for run in range(3):
                loads.append(os.getloadavg()[0])
                cmd = [str(BUILD / 'buzzrig_chug_shell_test'), '--bench', str(ins[sr]), str(block)] + (['full'] if chain != 'all-off' else [])
                text = subprocess.run(cmd, capture_output=True, text=True, check=True).stdout
                for m in pat.finditer(text):
                    rows.setdefault(m.group(1).strip(), []).append(tuple(float(m.group(i)) for i in (2, 3, 4, 5)))
            blk = 1e6 * block / sr
            for cfg, v in rows.items():
                mean, p50, p99, mx = (statistics.median(c[i] for c in v) for i in range(4))
                mxmax = max(c[3] for c in v)
                print(f'{sr:6d} {block:5d} {blk:9.0f}  {cfg:<20} {mean:8.1f} {p50:7.1f} {p99:8.1f} {100 * p99 / blk:6.1f} {mxmax:8.0f} {100 * mxmax / blk:6.1f}   {statistics.mean(loads):.1f}')
                verdict(f'A1 {chain} {sr} Hz block {block} {cfg}: median p99 < 70 % of block', 100 * p99 / blk < 70, f'{100 * p99 / blk:.1f} %')
                verdict(f'A2 {chain} {sr} Hz block {block} {cfg}: max < block duration', mxmax < blk, f'{100 * mxmax / blk:.1f} %, load {statistics.mean(loads):.1f}')
            if 'Legacy Chug 50 %' in rows and 'Advanced Sub 0 %' in rows:
                lm = statistics.median(c[0] for c in rows['Legacy Chug 50 %'])
                am = statistics.median(c[0] for c in rows['Advanced Sub 0 %'])
                print(f'       cost of Advanced over Legacy (median mean): {am - lm:+.1f} us per block = {1000 * (am - lm) / (block / sr * 1000):.1f} us per ms of audio')


def section_a2():
    print('\n===== A3. Spike analysis (probe --time): is the call-time tail deterministic (DSP) or random (scheduler)? =====')
    print('Advanced engine, Chug 50 %, Sub 0 %, all other sections off, stereo DI A01 (47 s), 3 identical runs; the per-block MINIMUM over the runs is the')
    print('deterministic cost of that block (a scheduler hit would not repeat in the same block).')
    x = read_di('A01')
    from scipy.signal import resample_poly
    ins = {48000: x, 96000: resample_poly(x, 2, 1)}
    for sr, block in ((48000, 64), (96000, 511), (96000, 1024)):
        f = RUN / f'a3_{sr}.wav'
        write(f, np.stack([ins[sr], ins[sr]], 1), sr)
        runs = []
        for r in range(3):
            csv = RUN / f'a3_{sr}_{block}_{r}.csv'
            probe_cmd = [str(BUILD / 'buzzrig_tails_probe'), '--shell', 'buzz', '--in', str(f), '--out', str(RUN / 'a3_out.wav'), '--block', str(block), '--all-off',
                         '--set', 'chugAdv_engine=1', '--set', 'chugAdv_chug=50', '--set', 'chugAdv_sub_mix=0', '--time', str(csv)]
            subprocess.run(probe_cmd, capture_output=True, check=True)
            runs.append(np.loadtxt(csv, delimiter=','))
        n = min(len(r) for r in runs)
        t = np.stack([r[:n, 1] for r in runs])
        blk = 1e6 * block / sr
        mn = t.min(axis=0)
        spikes = np.where(t[0] > 5 * np.median(t))[0]
        common = set(np.where(t[0] > 5 * np.median(t))[0]) & set(np.where(t[1] > 5 * np.median(t))[0]) & set(np.where(t[2] > 5 * np.median(t))[0])
        print(f'{sr} Hz block {block} (block {blk:.0f} us, {n} blocks, load {os.getloadavg()[0]:.1f}): median {np.median(t):.0f} us, p99 {np.percentile(t, 99):.0f} us ({100 * np.percentile(t, 99) / blk:.1f} %), '
              f'max of runs {t.max():.0f} us ({100 * t.max() / blk:.0f} %), deterministic max (max of per-block minimum) {mn.max():.0f} us ({100 * mn.max() / blk:.0f} %); '
              f'blocks over block duration per run {[int((t[i] > blk).sum()) for i in range(3)]}, in all three runs {int((mn > blk).sum())}; '
              f'blocks > 5x median per run {[int((t[i] > 5 * np.median(t)).sum()) for i in range(3)]}, repeating in all three {len(common)}')
        verdict(f'A3 {sr} Hz block {block} Advanced: no block over the block duration in all three runs (deterministic)', int((mn > blk).sum()) == 0,
                f'{int((mn > blk).sum())} blocks, worst {100 * mn.max() / blk:.0f} % of the block')


# ---------------------------------------------------------------- B: mono
def xcorr_lag(x, y, maxlag=400):
    n = len(x)
    f = np.fft.rfft(x, 2 * n) * np.conj(np.fft.rfft(y, 2 * n))
    c = np.fft.irfft(f)
    c = np.concatenate([c[-maxlag:], c[:maxlag + 1]])
    return int(np.argmax(np.abs(c))) - maxlag  # y delayed by -lag relative to x => lag negative


def section_b():
    print('\n===== B. Mono (1 channel), 48 kHz, DI A01 first 20 s; latency test: 0.3 FS single-sample impulse =====')
    x = read_di('A01', 20)
    n = len(x)
    mono_in, st_in = RUN / 'b_mono.wav', RUN / 'b_stereo.wav'
    write(mono_in, x)
    write(st_in, np.stack([x, x], 1))
    imp = np.zeros(SR)
    imp[4800] = 0.3  # single-sample impulse: the delay is the index of the output peak minus 4800
    write(RUN / 'b_imp_mono.wav', imp)
    write(RUN / 'b_imp_st.wav', np.stack([imp, imp], 1))
    cfgs = [('Legacy Chug 50', ['chugAdv_engine=0', 'chug=50'], ['chug=50']),
            ] + [(f'Advanced Sub {s}', ['chugAdv_engine=1', 'chugAdv_chug=50', f'chugAdv_sub_mix={s}'], ['chug=50', f'sub_mix={s}']) for s in (0, 50, 100)]
    # The satellite starts in the Advanced topology; Legacy has no satellite counterpart.
    for block in (64, 512):
        print(f'\n-- block {block}, 48 kHz; params: Chug 50 %, Low Cut 85, Focus 145, Trim 0, Tight; all other BuzzRig sections off')
        for name, bz_sets, sat_sets in cfgs:
            tag = f'{name.replace(" ", "_")}_{block}'
            im, ym = probe('buzz', mono_in, RUN / f'b_{tag}_mono.wav', block, bz_sets)
            is_, ys = probe('buzz', st_in, RUN / f'b_{tag}_st.wav', block, bz_sets)
            # Delay test with Chug 0 % / Sub 0 % (pure delay).
            dl_sets = ['chugAdv_engine=0', 'chug=0'] if name.startswith('Legacy') else ['chugAdv_engine=1', 'chugAdv_chug=0', 'chugAdv_sub_mix=0']
            ib, yb = probe('buzz', RUN / 'b_imp_mono.wav', RUN / f'b_{tag}_bm.wav', block, dl_sets)
            ibs, ybs = probe('buzz', RUN / 'b_imp_st.wav', RUN / f'b_{tag}_bs.wav', block, dl_sets)
            d = np.max(np.abs(ym - ys[:, 0]))
            lag_m, lag_s = int(np.argmax(np.abs(yb))) - 4800, int(np.argmax(np.abs(ybs[:, 0]))) - 4800
            lat = (int(im['latency_start']), int(im['latency_end']), int(is_['latency_start']), int(is_['latency_end']))
            print(f'BuzzRig {name:<18} ch {im["channels"]}/{is_["channels"]}  PDC mono {lat[0]}/{lat[1]} stereo {lat[2]}/{lat[3]}  impulse delay (Chug 0 %) mono {lag_m} stereo {lag_s}  '
                  f'mono-vs-L max diff {d:.3e}  peak {im["peak"]}  non-finite {im["nonfinite"]}/{is_["nonfinite"]}')
            verdict(f'B1 BuzzRig block {block} {name}: finite', im['nonfinite'] == '0' and is_['nonfinite'] == '0')
            verdict(f'B2 BuzzRig block {block} {name}: PDC equal mono/stereo and = impulse delay (Chug 0 %) +-1', len(set(lat)) == 1 and lag_m == lat[0] and lag_m == lag_s,
                    f'PDC {lat[0]}, measured {lag_m}/{lag_s}')
            verdict(f'B3 BuzzRig block {block} {name}: mono = left of stereo <= 1e-7', d <= 1e-7, f'{d:.2e}')
            if name.startswith('Advanced'):
                # satellite: its own PDC = module latency; BuzzRig front latency = BuzzRig PDC - satellite PDC
                sm, ysm = probe('sat', mono_in, RUN / f'b_{tag}_sat_mono.wav', block, sat_sets)
                ss, yss = probe('sat', st_in, RUN / f'b_{tag}_sat_st.wav', block, sat_sets)
                sbm, ysbm = probe('sat', RUN / 'b_imp_mono.wav', RUN / f'b_{tag}_sat_bm.wav', block, ['chug=0', 'sub_mix=0'])
                front = int(im['latency_start']) - int(sm['latency_start'])
                delayed = np.concatenate([np.zeros(front), x])[:n]
                dm = RUN / f'b_{tag}_sat_delayed.wav'
                write(dm, delayed)
                sd, ysd = probe('sat', dm, RUN / f'b_{tag}_sat_delayed_out.wav', block, sat_sets)
                ds = np.max(np.abs(ysm - yss[:, 0]))
                dx = np.max(np.abs(ym - ysd))
                lag_sat = int(np.argmax(np.abs(ysbm))) - 4800
                latS = (int(sm['latency_start']), int(sm['latency_end']), int(ss['latency_start']), int(ss['latency_end']))
                print(f'Satellite {name:<16} ch {sm["channels"]}/{ss["channels"]}  PDC mono {latS[0]}/{latS[1]} stereo {latS[2]}/{latS[3]}  impulse delay (Chug 0 %) mono {lag_sat}  '
                      f'mono-vs-L max diff {ds:.3e}  BuzzRig front latency {front}  BuzzRig mono vs satellite(delayed input) max diff {dx:.3e}  non-finite {sm["nonfinite"]}/{ss["nonfinite"]}/{sd["nonfinite"]}')
                verdict(f'B1 satellite block {block} {name}: finite', sm['nonfinite'] == ss['nonfinite'] == sd['nonfinite'] == '0')
                verdict(f'B2 satellite block {block} {name}: PDC equal mono/stereo and = impulse delay (Chug 0 %) +-1', len(set(latS)) == 1 and lag_sat == latS[0], f'PDC {latS[0]}, measured {lag_sat}')
                verdict(f'B3 satellite block {block} {name}: mono = left of stereo <= 1e-7', ds <= 1e-7, f'{ds:.2e}')
                verdict(f'B4 block {block} {name}: BuzzRig mono = satellite mono (input delayed by {front}) <= 1e-7', dx <= 1e-7, f'{dx:.2e}')


# ---------------------------------------------------------------- C: complex stereo
def section_c():
    print('\n===== C. Complex stereo through the BuzzRig shell, 48 kHz, block 512, first 24 s of DI A01 (L) / DI A04 -6 dB (R) =====')
    a1 = read_di('A01', 24)
    a4 = read_di('A04', 24) * 0.5
    n = min(len(a1), len(a4))
    a1, a4 = a1[:n], a4[:n]
    z = np.zeros(n)
    signals = {'same L=R': (a1, a1), 'anti L=-R': (a1, -a1), 'diff A01/A04': (a1, a4), 'L only': (a1, z), 'R only': (z, a1)}
    for k, (l, r) in signals.items():
        write(RUN / f'c_{k.replace(" ", "_").replace("/", "_").replace("=", "")}.wav', np.stack([l, r], 1))
    engines = [('Legacy', ['chugAdv_engine=0', 'chug=50']),
               ('Adv Sub 0', ['chugAdv_engine=1', 'chugAdv_chug=50', 'chugAdv_sub_mix=0']),
               ('Adv Sub 50', ['chugAdv_engine=1', 'chugAdv_chug=50', 'chugAdv_sub_mix=50']),
               ('Adv Sub 100', ['chugAdv_engine=1', 'chugAdv_chug=50', 'chugAdv_sub_mix=100']),
               ('Adv Sub 100 Wide', ['chugAdv_engine=1', 'chugAdv_chug=50', 'chugAdv_sub_mix=100', 'chugAdv_mode=1'])]
    skip = SR // 2
    res = {}
    print('metrics over samples 0.5 s..end of the output (PDC is not trimmed; both engines see the same input)')
    print(f'{"signal":<14}{"StIn":>4} {"engine":<17}{"L dB":>8}{"R dB":>8}{"M dB":>8}{"S dB":>8}{"M-S dB":>8}{"corr":>7}{"L-R dB":>8}{"peak dBFS":>10}')
    for sname, (l, r) in signals.items():
        fn = RUN / f'c_{sname.replace(" ", "_").replace("/", "_").replace("=", "")}.wav'
        for stin in (0, 1):
            for ename, sets in engines:
                tag = f'{fn.stem}_{stin}_{ename.replace(" ", "_")}'
                info, y = probe('buzz', fn, RUN / f'{tag}.wav', 512, sets + [f'stereoIn={stin}'])
                yl, yr = y[skip:, 0], y[skip:, 1]
                m, s = 0.5 * (yl + yr), 0.5 * (yl - yr)
                rl, rr, rm, rs = rms(yl), rms(yr), rms(m), rms(s)
                corr = float(np.corrcoef(yl, yr)[0, 1]) if rl > 1e-9 and rr > 1e-9 else float('nan')
                res[(sname, stin, ename)] = dict(L=rl, R=rr, M=rm, S=rs, corr=corr, peak=float(np.max(np.abs(y[skip:]))),
                                                 nf=int(info['nonfinite']), lr=float(np.max(np.abs(yl - yr))),
                                                 pl=float(np.max(np.abs(yl))), pr=float(np.max(np.abs(yr))))
                print(f'{sname:<14}{stin:>4} {ename:<17}{db(rl):8.2f}{db(rr):8.2f}{db(rm):8.2f}{db(rs):8.2f}{db(rm) - db(rs):8.1f}{corr:7.3f}{db(rl) - db(rr):8.2f}{db(res[(sname, stin, ename)]["peak"]):10.2f}', flush=True)
    for sname, (l, r) in signals.items():
        print(f'input {sname:<14} L {db(rms(l)):7.2f} dB  R {db(rms(r)):7.2f} dB  M {db(rms(0.5 * (l + r))):7.2f} dB  S {db(rms(0.5 * (l - r))):7.2f} dB')
    names = [e for e, _ in engines]
    print()
    verdict('C1 no NaN/Inf in any case', all(v['nf'] == 0 for v in res.values()), f'{len(res)} renders')
    for stin in (0, 1):
        for e in names:
            v = res[('same L=R', stin, e)]
            verdict(f'C2 same L=R, StIn {stin}, {e}: L=R', v['lr'] <= 1e-7, f'{v["lr"]:.2e}')
    for e in names:
        v = res[('anti L=-R', 0, e)]
        verdict(f'C3 anti, StIn 0, {e}: silent', v['peak'] <= 1e-6, f'{db(v["peak"]):.1f} dBFS')
        v = res[('anti L=-R', 1, e)]
        verdict(f'C4 anti, StIn 1, {e}: mid >= 40 dB below side', db(v['M']) - db(v['S']) <= -40, f'M-S {db(v["M"]) - db(v["S"]):.1f} dB')
    for sname, silent in (('L only', 'pr'), ('R only', 'pl')):
        for e in names:
            v = res[(sname, 1, e)]
            verdict(f'C5 {sname}, StIn 1, {e}: silent channel stays silent', v[silent] <= 1e-6, f'{db(v[silent]):.1f} dBFS')
    ref = res[('diff A01/A04', 1, 'Legacy')]
    for e in names[1:]:
        v = res[('diff A01/A04', 1, e)]
        dlr = (db(v['L']) - db(v['R'])) - (db(ref['L']) - db(ref['R']))
        dms = (db(v['M']) - db(v['S'])) - (db(ref['M']) - db(ref['S']))
        dc = v['corr'] - ref['corr']
        verdict(f'C6 diff, StIn 1, {e} vs Legacy: L-R level / mid-side / corr', abs(dlr) <= 1.0 and abs(dms) <= 1.5 and abs(dc) <= 0.10,
                f'dLR {dlr:+.2f} dB, dM/S {dms:+.2f} dB, dcorr {dc:+.3f}')
    for stin in (0, 1):
        for sname, key in (('same L=R', 'M'), ('diff A01/A04', 'M'), ('anti L=-R', 'S')):
            if sname == 'anti L=-R' and stin == 0:
                continue
            for e in ('Adv Sub 50', 'Adv Sub 100'):
                a, b = res[(sname, stin, 'Adv Sub 0')][key], res[(sname, stin, e)][key]
                verdict(f'C7 {sname}, StIn {stin}, {e}: {key} not below Sub 0 by more than 0.5 dB', db(b) - db(a) >= -0.5, f'{db(b) - db(a):+.2f} dB')


# ---------------------------------------------------------------- D: hot switch
def detect_onsets(x):
    def smooth(v, ms):
        k = max(1, int(SR * ms / 1000))
        return np.sqrt(np.convolve(v * v, np.ones(k) / k, mode='same'))
    e5 = smooth(x, 5)
    back = int(0.08 * SR)
    thr = 10 ** (-45 / 20)
    cand = np.where((e5[back:] > 3 * e5[:-back] + 1e-9) & (e5[back:] > thr))[0] + back
    ons, last = [], -10 ** 9
    for i in cand:
        if i - last > int(0.15 * SR):
            ons.append(int(i))
            last = i
    return ons


def section_d():
    print('\n===== D. Hot engine switch (chugAdv_engine toggled between blocks), 48 kHz, DI A01 first 40 s =====')
    x = read_di('A01', 40)
    src = RUN / 'd_in.wav'
    write(src, x)
    ons = detect_onsets(x)
    picked, last = [], -10 ** 9
    for o in ons:
        if o - last >= int(0.8 * SR) and o > SR:
            picked.append(o)
            last = o
    picked = picked[:10]
    lat = 116
    print(f'onsets detected {len(ons)}, used {len(picked)} (spacing >= 0.8 s): {picked}')
    sets_pos = {'loud (+40 ms)': [o + lat + int(0.040 * SR) for o in picked], 'decay (+350 ms)': [o + lat + int(0.350 * SR) for o in picked]}
    print('params: all other sections off, Legacy Chug 50 %, Advanced Chug 50 % / Low Cut 85 / Focus 145 / Trim 0 / Tight, Sub as listed; toggle sequence Legacy->Advanced->Legacy...')
    win, w5, w10 = int(0.5 * SR), int(0.005 * SR), int(0.010 * SR)
    for block in (64, 512):
        for sub in (0, 100):
            base = ['chug=50', 'chugAdv_chug=50', f'chugAdv_sub_mix={sub}']
            _, leg = probe('buzz', src, RUN / f'd_leg_{block}_{sub}.wav', block, base + ['chugAdv_engine=0'])
            _, adv = probe('buzz', src, RUN / f'd_adv_{block}_{sub}.wav', block, base + ['chugAdv_engine=1'])
            leg, adv = leg.reshape(-1), adv.reshape(-1)
            nat = {k: np.abs(np.diff(v)) for k, v in (('Legacy', leg), ('Advanced', adv))}
            print(f'\n-- block {block}, Sub {sub} %: natural |dy| of the steady engines: Legacy p99.9 {np.percentile(nat["Legacy"][SR:], 99.9):.4f} max {nat["Legacy"].max():.4f}; '
                  f'Advanced p99.9 {np.percentile(nat["Advanced"][SR:], 99.9):.4f} max {nat["Advanced"].max():.4f} (FS)')
            for sname, pos in sets_pos.items():
                info, y = probe('buzz', src, RUN / f'd_sw_{block}_{sub}_{sname[:4]}.wav', block, base + ['chugAdv_engine=0'],
                                toggle='chugAdv_engine=0,1', at=pos)
                y = y.reshape(-1)
                tbs = [int(v) for v in info['toggle_blocks'].split(',') if v]
                rows = []
                for k, b in enumerate(tbs):
                    to_adv = (k % 2 == 0)
                    inc, out = (adv, leg) if to_adv else (leg, adv)
                    lo, hi = b - w5, b + w5
                    d = np.abs(np.diff(out[lo - 1:hi]))
                    natural = float(np.max(np.delete(d, w5)) if len(d) > w5 else np.max(d))
                    seg_ref = inc[b:b + win]
                    err = np.abs(y[b:b + win] - seg_ref)
                    local_pk = float(np.max(np.abs(inc[b:b + int(0.1 * SR)]))) or 1e-9
                    tol = local_pk * 10 ** (-50 / 20)
                    bad = np.where(err > tol)[0]
                    gap_ms = 1000.0 * (bad[-1] + 1) / SR if len(bad) else 0.0
                    first10 = float(np.max(err[:w10]))
                    dz = 0
                    while dz < 480 and b + dz < len(y) and abs(y[b + dz]) < 1e-7 and abs(inc[b + dz]) > 1e-4:
                        dz += 1
                    # step = largest inter-sample difference from the boundary through the end of a dropout (entry AND exit edge);
                    # entry = |y[b]-y[b-1]| alone. (The exit edge was added to the metric after the first run showed 58-sample dropouts.)
                    entry = abs(y[b] - y[b - 1])
                    step = float(np.max(np.abs(np.diff(y[b - 1:b + dz + 2]))))
                    rows.append((b, 'L->A' if to_adv else 'A->L', step, natural, step / max(natural, 1e-9), gap_ms, db(first10 / local_pk), dz))
                for r in rows:
                    print(f'   {sname:<16} sample {r[0]:8d} {r[1]}  step {r[2]:.5f} ({db(r[2]):+6.1f} dBFS)  natural {r[3]:.5f}  ratio {r[4]:6.2f} ({db(r[4]):+5.1f} dB)  gap {r[5]:6.1f} ms  err10ms {r[6]:+6.1f} dB  dropout {r[7]} smp')
                for dirn in ('L->A', 'A->L'):
                    rr = [r for r in rows if r[1] == dirn]
                    if not rr:
                        continue
                    print(f'   => {sname} {dirn}: n {len(rr)}  ratio median {statistics.median(r[4] for r in rr):.2f} max {max(r[4] for r in rr):.2f}  gap median {statistics.median(r[5] for r in rr):.1f} max {max(r[5] for r in rr):.1f} ms  dropout max {max(r[7] for r in rr)} smp')
                    tag = f'block {block}, Sub {sub}, {sname}, {dirn}'
                    verdict(f'D1 click ratio <= 2.0: {tag}', max(r[4] for r in rr) <= 2.0, f'max {max(r[4] for r in rr):.2f}')
                    verdict(f'D2 gap <= 10 ms: {tag}', max(r[5] for r in rr) <= 10.0, f'max {max(r[5] for r in rr):.1f} ms')
                    verdict(f'D3 dropout <= 8 samples: {tag}', max(r[7] for r in rr) <= 8, f'max {max(r[7] for r in rr)}')
                verdict(f'D0 finite: block {block}, Sub {sub}, {sname}', info['nonfinite'] == '0')


# ---------------------------------------------------------------- E: registry + fixtures
def section_e():
    print('\n===== E. Parameter registry and fixtures 00b =====')
    cand = BUILD / 'buzzrig_render'
    for exe in (BASE, cand):
        text = subprocess.run([str(exe), '--print-params'], capture_output=True, text=True, check=True).stdout
        lines = text.splitlines()
        h139 = hashlib.sha256(('\n'.join(lines[:139]) + '\n').encode()).hexdigest()[:16]
        print(f'{exe}: sha256 {hashlib.sha256(exe.read_bytes()).hexdigest()[:16]}  print-params {len(lines)} lines, {len(lines) - 1} IDs; first 139 lines sha256[:16] {h139}')
        verdict(f'E2 {exe.parent.parent.name}: first 139 lines keep the 04-sub-c base hash c4b2e436923fe6a8', h139 == 'c4b2e436923fe6a8')
    import runpy
    reg = runpy.run_path(str(HERE / '00b-od-drt.py'))
    for exe in (BASE, cand):
        try:
            n = reg['registry_check'](exe)
            verdict(f'E1 {exe.parent.parent.name}: 130 previous IDs unchanged and in order, new IDs known ({n} total)', True)
        except AssertionError as err:
            verdict(f'E1 {exe.parent.parent.name}: registry contract', False, str(err))
    # 00b-restore-override.py is not run: it needs a baseline built BEFORE the restore-override fix (it fails by design when the
    # baseline already contains the fix: "Defect not reproduced on baseline"), and it has no parameter-count dependency.
    for script in ('00b-od-drt', '00b-chug', '00b-v4', '00b-nam-cab', '00b-v4-nam-ir'):
        work = RUN / f'e_{script}'
        if work.exists():
            import shutil
            shutil.rmtree(work)
        proc = subprocess.run([sys.executable, str(HERE / f'{script}.py'), str(BASE), str(cand), str(work)], capture_output=True, text=True)
        tail = (proc.stdout + proc.stderr).strip().splitlines()[-3:]
        print(f'\n{script}.py base={BASE.parent.parent.name} candidate={cand.parent.parent.name}: exit {proc.returncode}')
        for line in tail:
            print('    ' + line[:240])
        verdict(f'E3 {script}.py exit 0', proc.returncode == 0)


for sec in SECTIONS:
    {'a': section_a, 'a2': section_a2, 'b': section_b, 'c': section_c, 'd': section_d, 'e': section_e}[sec]()

print('\nGate summary')
for k, v in verdicts:
    print(f'  {"PASS" if v else "FAIL"}  {k}')
print(f'{sum(v for _, v in verdicts)}/{len(verdicts)} PASS')
