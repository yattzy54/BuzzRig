#!/usr/bin/env python3
"""SPEC-V2 §7: 5 контрольных цепочек, BuzzRig vs Gojira X на реальных DI. Офлайн-часть.

  python chains_ab.py prepare   # входы, рендеры BuzzRig (полная цепочка + изолированный эффект), план для REAPER
  python chains_ab.py analyse   # после ab_reaper.lua: фиксированный тракт, выравнивание, LUFS, метрики, раскладка проекта

Изолированный эффект (SPEC-V2 §7): эффект-часть обеих версий проходит через ОДИН фиксированный последующий тракт —
Amp+Cab BuzzRig (те же параметры, что в полной цепочке; всё остальное выключено). Для «Чистого стереозвука» эффекты
стоят после фиксированного CLN Amp+Cab (Chorus перенесён за усилитель, CLN почти линеен). «Пространственный хвост»
без Amp/Cab: изолированный = полный.
Зависимости: numpy, scipy, soundfile, pyloudnorm (venv вне проекта) + ../../regression/regress.py (map_case).
"""
from __future__ import annotations
import csv, json, random, subprocess, sys
from pathlib import Path
import numpy as np
import soundfile as sf

HERE = Path(__file__).resolve().parent
G = HERE.parents[1]
ROOT = G.parents[1]
sys.path.insert(0, str(G / 'regression'))
import regress as R  # noqa: E402

RUN = G / 'v2/runs/2026-12-19-v2'
REF = RUN / 'raw/reference'
BIN = ROOT / 'build/buzzrig_render'
SR = 48000
W = HERE / 'work'           # renders
IN = W / 'in'
CAND = W / 'buzzrig'
GOJ = W / 'gojira'          # REAPER renders (effects-only Gojira)
FIX = W / 'fixed'

CHAINS = {
    'low_rhythm':   {'title': 'Низкий ритм', 'inputs': ['A01', 'A02', 'A06', 'B01'], 'amp': True},
    'pedal':        {'title': 'Педаль', 'inputs': ['A04', 'B02'], 'amp': True},
    'clean_stereo': {'title': 'Чистый стереозвук', 'inputs': ['A03', 'B02'], 'amp': 'pre'},
    'space':        {'title': 'Пространственный хвост', 'inputs': ['A04', 'B02'], 'amp': False},
    'wide_rhythm':  {'title': 'Ширина ритма', 'inputs': ['A06', 'B01'], 'amp': True},
}
AMP_KEYS = ('ampSecOn', 'ampCabLink', 'ampChannel', 'ampGain', 'ampBass', 'ampMid', 'ampTreble', 'ampMaster', 'ampPresence',
            'ampDepth', 'ampUseNam', 'ampNormNam', 'cabSecOn', 'cabAOn', 'cabAMicPos', 'cabAMicDist', 'cabALevel', 'cabAPan',
            'cabAPhase', 'cabBOn', '_extra_args')   # _extra_args: --cab-preset из «Cab Type» (map_case)
GOJ_AMP_CAB = (32, 57)       # Active Amp Section, Active Cab Section


def ref_case(chain, inp):
    if chain == 'pedal':
        return f's5_chain_pedal_wow_pass_{inp}'
    return f'chain_{chain}_{inp}' if inp.startswith('A') else f's4_chain_{chain}_{inp}'


def load_cases():
    rows = {}
    for r in R.read_csv(RUN / 'plan.csv'):
        if r['case'].startswith('chain_'):
            rows[r['case']] = dict(r, automation=r.get('automation', ''))
    for fn in ('stage4-plan.tsv', 'stage5-plan.tsv'):
        for line in (RUN / fn).read_text().splitlines()[1:]:
            f = line.split('\t')
            if 'chain' in f[0] and not f[0].endswith('_tail'):
                rows[f[0]] = {'case': f[0], 'input': f[2], 'requested_parameters': f[3], 'mode': 'Mono',
                              'automation': f[7] if fn.startswith('stage5') else ''}
    for r in rows.values():
        r['params'] = {int(k): float(v) for k, v in (p.split('=', 1) for p in r['requested_parameters'].split(';') if '=' in p)}
    settings = R.load_settings(set(rows))
    for fn, st_col in (('stage4.tsv', 3), ('stage5.tsv', 2)):
        for line in (RUN / fn).read_text().splitlines()[1:]:
            f = line.split('\t')
            if f[0] in rows and f[st_col] == 'ok':
                settings[f[0]] = {int(k): (None, v) for k, v in (p.split('=', 1) for p in f[-1].split(';') if '=' in p and p.split('=')[0].isdigit())}
    mapping = R.load_mapping()
    out = []
    for chain, c in CHAINS.items():
        for inp in c['inputs']:
            rc = ref_case(chain, inp)
            row = rows[rc]
            ours, notes = R.map_case(row, settings, mapping)
            if chain == 'clean_stereo':           # unmapped in mapping.csv: Gojira DLY Sync=Host, Note=1/8D @ 120 BPM
                ours.update(dlySync=1, dlyNote=4)
            ours['_bpm'] = 120
            out.append({'chain': chain, 'input': inp, 'ref_case': rc, 'di': row['input'], 'gojira_params': row['params'],
                        'automation': row['automation'], 'ours': ours, 'notes': notes, 'ref_full': str(REF / f'{rc}.wav')})
    return out


def to_stereo48(src, dest):
    if not dest.exists():
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', str(src), '-ar', str(SR)] + R.upmix_filter(src) +
                       ['-c:a', 'pcm_f32le', str(dest)], check=True)
    return dest


def br(inp, out, params, extra=()):
    cmd = [str(BIN), '--in', str(inp), '--out', str(out), '--all-off', '--compensate-latency', '--quiet', '--tail-sec', '0']
    bpm = params.get('_bpm')
    if bpm:
        cmd += ['--bpm', str(bpm)]
    for k, v in params.items():
        if not k.startswith('_'):
            cmd += ['--set', f'{k}={v:g}' if isinstance(v, (int, float)) else f'{k}={v}']
    if params.get('cabSecOn'):
        cmd += list(params.get('_extra_args') or [])   # Cab A/B = встроенный пресет по «Cab Type» эталона
    cmd += list(extra)
    subprocess.run(cmd, check=True, capture_output=True)
    return cmd


def split(ours):
    amp = {k: v for k, v in ours.items() if k in AMP_KEYS}
    fx = {k: v for k, v in ours.items() if k not in AMP_KEYS}
    fx.update(ampSecOn=0, cabSecOn=0)
    return fx, amp


def fixed_path_params(amp):
    p = dict(amp); p.update(stereoIn=1, _bpm=120)   # keep L/R of the effect output (Doubler, Chorus)
    return p


def param_table():
    out = subprocess.run([str(BIN), '--print-params'], capture_output=True, text=True, check=True).stdout
    return {r['id']: r for r in csv.DictReader(out.splitlines(), delimiter='\t')}


def normalize(params, table):
    """plain units -> host-normalized 0..1 (JUCE NormalisableRange: ((v-min)/(max-min))^skew), keyed by display name."""
    out = []
    for k, v in params.items():
        if k.startswith('_') or k not in table:
            continue
        t = table[k]; lo, hi, sk = float(t['min']), float(t['max']), float(t['skew'])
        x = min(1.0, max(0.0, (float(v) - lo) / (hi - lo)))
        out.append(f"{t['name']}={x ** sk if t['type'] == 'float' else x:.9f}")
    return ';'.join(out)


RATE_CONTROL = [('baseline', 'impulse', {}), ('transpose_-05', 's2', {'transpose': -5}),
                ('delay_free_400', 'burst', {'postFxSecOn': 1, 'dlyOn': 1, 'dlySync': 0, 'dlyTime': 400, 'dlyFb': 40, 'dlyMix': 30, 'dlyPingPong': 0}),
                ('reverb_mid', 'impulse', {'postFxSecOn': 1, 'revOn': 1, 'revDecay': 5.5, 'revMix': 100, 'revShimmer': 0})]
ALL_OFF = {'pitchSecOn': 1, 'preFxSecOn': 0, 'ampSecOn': 0, 'eqSecOn': 0, 'cabSecOn': 0, 'postFxSecOn': 0, 'gateThresh': -96,
           'transpose': 0, 'chug': 0, 'doublerOn': 0, 'odOn': 0, 'wowOn': 0, 'octOn': 0, 'drtOn': 0, 'phsrOn': 0, 'chrOn': 0,
           'dlyOn': 0, 'revOn': 0, 'pitchHq': 0, 'inputGain': 0, 'outputGain': 0, 'stereoIn': 0}


def prepare():
    for d in (IN, CAND, GOJ, FIX):
        d.mkdir(parents=True, exist_ok=True)
    cases = load_cases()
    T = param_table()
    plan = []
    for c in cases:
        tag = f"{c['chain']}_{c['input']}"
        di = to_stereo48(Path(c['di']), IN / f"DI_{c['input']}.wav")
        fx, amp = split(c['ours'])
        c['di48'] = str(di)
        # full chain BuzzRig (pedal = REAPER: WOW automation)
        if c['chain'] != 'pedal':
            c['cmd_full'] = ' '.join(br(di, CAND / f'full_{tag}.wav', c['ours']))
        # effects-only
        if c['chain'] == 'clean_stereo':
            pre = FIX / f'pre_clean_{c["input"]}.wav'
            br(di, pre, fixed_path_params(amp))
            c['fx_input'] = str(pre)
            fx_only = {k: v for k, v in fx.items()}
            br(pre, CAND / f'fx_{tag}.wav', dict(fx_only, stereoIn=1))
            x, sr = sf.read(pre, always_2d=True)          # Gojira runs in Mono input mode: feed it the left channel only
            sf.write(FIX / f'pre_clean_{c["input"]}_mono.wav', x[:, 0].astype(np.float32), sr, subtype='FLOAT')
            c['goj_input'] = str(FIX / f'pre_clean_{c["input"]}_mono.wav')
        elif c['chain'] == 'space':
            c['fx_input'] = str(di)
        else:
            c['fx_input'] = str(di)
            if c['chain'] != 'pedal':
                br(di, CAND / f'fx_{tag}.wav', fx)
        gp = dict(c['gojira_params'])
        if c['chain'] in ('low_rhythm', 'pedal', 'wide_rhythm', 'clean_stereo'):
            for i in GOJ_AMP_CAB:
                gp[i] = 0
        c['gojira_fx_params'] = gp
        if c['chain'] != 'space':
            plan.append({'id': f'goj_fx_{tag}', 'kind': 'gojira', 'input': c.get('goj_input', c['di']),   # original mono DI, as in V2
                         'params': ';'.join(f'{k}={v:g}' for k, v in sorted(gp.items())), 'automation': c['automation'], 'bpm': 120})
        if c['chain'] == 'pedal':      # BuzzRig in REAPER with the same WOW envelope (full + effects-only)
            plan.append({'id': f'br_full_{tag}', 'kind': 'buzzrig_vst3', 'input': str(di), 'params': normalize(dict(ALL_OFF, **c['ours']), T),
                         'automation': c['automation'].replace('9|', 'WOW Pedal|', 1), 'bpm': 120})
            plan.append({'id': f'br_fx_{tag}', 'kind': 'buzzrig_vst3', 'input': str(di), 'params': normalize(dict(ALL_OFF, **fx), T),
                         'automation': c['automation'].replace('9|', 'WOW Pedal|', 1), 'bpm': 120})
    # host control: BuzzRig AU and VST3 in REAPER vs buzzrig_render, low rhythm A01
    c = next(x for x in cases if x['chain'] == 'low_rhythm' and x['input'] == 'A01')
    for fmt in ('AU', 'VST3'):
        plan.append({'id': f'br_{fmt.lower()}_control_low_rhythm_A01', 'kind': 'buzzrig_' + fmt.lower(), 'input': c['di48'],
                     'params': normalize(dict(ALL_OFF, **c['ours']), T), 'automation': '', 'bpm': 120})
    for name, sig, p in RATE_CONTROL:          # SPEC-V2 §7 «контрольно в REAPER»: same signals as rates_check.py
        for sr in (44100, 48000, 96000):
            plan.append({'id': f'br_au_rate_{name}_{sr}', 'kind': 'buzzrig_au', 'input': str(HERE / f'rates/in/{sig}_{sr}.wav'),
                         'params': normalize(dict(ALL_OFF, **p), T), 'automation': '', 'bpm': 120, 'rate': sr})
    with open(HERE / 'reaper-plan.tsv', 'w', newline='') as f:
        for r in plan:
            r.setdefault('rate', SR)
        w = csv.DictWriter(f, ['id', 'kind', 'input', 'params', 'automation', 'bpm', 'rate'], delimiter='\t'); w.writeheader(); w.writerows(plan)
    json.dump(cases, open(HERE / 'cases.json', 'w'), ensure_ascii=False, indent=1, default=str)
    print(f'cases={len(cases)} reaper_plan={len(plan)}')


# ====================================================================== analyse
import pyloudnorm as pyln  # noqa: E402
from scipy.signal import fftconvolve  # noqa: E402

REA = W / 'reaper'
AB = W / 'ab'
BANDS = [65 * 2 ** (k / 3) for k in range(22)]           # 1/3 octave 65 Hz … 8.3 kHz


def load(path):
    x, sr = sf.read(str(path), always_2d=True)
    assert sr == SR, (path, sr)
    if x.shape[1] == 1:
        x = np.repeat(x, 2, 1)
    return x[:, :2].astype(np.float64)


def lag_ms(a, b, max_ms=15, seconds=40):
    """lag (samples) of b relative to a (positive: b later). Envelope correlation (1 ms RMS of the mono sum, mean
    removed): robust to timbre/distortion differences, where waveform correlation locks onto riff periodicity."""
    n = min(len(a), len(b), seconds * SR)
    env = lambda x: np.sqrt(np.convolve(x[:n].mean(1) ** 2, np.ones(48) / 48, 'same'))
    x, y = env(a), env(b); x -= x.mean(); y -= y.mean()
    c = fftconvolve(y, x[::-1], 'full'); mid = n - 1; m = int(max_ms / 1000 * SR)
    seg = c[mid - m: mid + m + 1]; k = int(np.argmax(seg)) - m
    return k, float(seg.max() / (np.linalg.norm(x) * np.linalg.norm(y) + 1e-20))


def shift(b, k):
    return b[k:] if k >= 0 else np.vstack([np.zeros((-k, 2)), b])


def lufs(x):
    try:
        return pyln.Meter(SR).integrated_loudness(x)
    except ValueError:
        return float('nan')


def rms_db(x):
    return 20 * np.log10(np.sqrt(np.mean(x ** 2)) + 1e-12)


def band_db(x):
    f = np.fft.rfftfreq(8192, 1 / SR); acc = np.zeros(len(f)); n = 0
    w = np.hanning(8192)
    for i in range(0, len(x) - 8192, 4096):
        acc += np.abs(np.fft.rfft(x[i:i + 8192] * w)) ** 2; n += 1
    acc /= max(n, 1)
    return np.array([10 * np.log10(acc[(f >= b * 2 ** (-1 / 6)) & (f < b * 2 ** (1 / 6))].sum() + 1e-30) for b in BANDS])


def compare(ref, cand):
    """ref, cand: aligned (N,2). Returns metrics + worst 2 s windows (timbre distance after a constant LUFS offset)."""
    n = min(len(ref), len(cand)); ref, cand = ref[:n], cand[:n]
    act = np.convolve((ref.mean(1)) ** 2, np.ones(SR // 10) / (SR // 10), 'same') > 10 ** (-60 / 10)
    lr, lc = lufs(ref), lufs(cand)
    m = lambda x: x.mean(1); s = lambda x: (x[:, 0] - x[:, 1]) / 2
    out = {'dur_s': n / SR, 'lufs_ref': lr, 'lufs_cand': lc, 'd_lufs': lc - lr,
           'd_rms_L': rms_db(cand[act, 0]) - rms_db(ref[act, 0]), 'd_rms_R': rms_db(cand[act, 1]) - rms_db(ref[act, 1]),
           'd_rms_M': rms_db(m(cand)[act]) - rms_db(m(ref)[act]),
           'side_mid_ref_db': rms_db(s(ref)[act]) - rms_db(m(ref)[act]), 'side_mid_cand_db': rms_db(s(cand)[act]) - rms_db(m(cand)[act])}
    g = 10 ** (-(lc - lr) / 20) if np.isfinite(lc - lr) else 1.0
    bd = band_db(m(cand) * g) - band_db(m(ref))
    out['spec_rms_db_65-8k'] = float(np.sqrt(np.mean(bd ** 2)))
    out['spec_worst_band'] = f'{BANDS[int(np.argmax(np.abs(bd)))]:.0f} Hz {bd[int(np.argmax(np.abs(bd)))]:+.1f} dB'
    out['spec_low_65-250_db'] = float(np.mean(bd[:7])); out['spec_mid_250-2k_db'] = float(np.mean(bd[7:16])); out['spec_high_2k-8k_db'] = float(np.mean(bd[16:]))
    wins = []
    for t in range(0, n - 2 * SR, SR):
        a, b = ref[t:t + 2 * SR], cand[t:t + 2 * SR] * g
        if rms_db(a) < -50:
            continue
        d = band_db(b.mean(1)) - band_db(a.mean(1)); lev = rms_db(b) - rms_db(a)
        wins.append((float(np.sqrt(np.mean((d - d.mean()) ** 2))), t / SR, lev, float(np.sqrt(np.mean(d ** 2)))))
    wins.sort(reverse=True); pick = []
    for w_ in wins:
        if all(abs(w_[1] - p[1]) >= 4 for p in pick):
            pick.append(w_)
        if len(pick) == 3:
            break
    out['worst'] = [{'t_s': p[1], 'timbre_db': p[0], 'level_db': p[2]} for p in pick]
    return out, g


def run_fixed(inp_arr, out_path, amp, gain=1.0):
    tmp = out_path.with_suffix('.in.wav')
    sf.write(tmp, (inp_arr * gain).astype(np.float32), SR, subtype='FLOAT')
    br(tmp, out_path, fixed_path_params(amp)); tmp.unlink()
    return load(out_path)


def analyse():
    AB.mkdir(parents=True, exist_ok=True)
    cases = json.load(open(HERE / 'cases.json'))
    res, layout_rows = [], []
    for c in cases:
        tag = f"{c['chain']}_{c['input']}"
        fx, amp = split(c['ours'])
        variants = {}
        # --- full chain
        cand_full = CAND / f'full_{tag}.wav' if c['chain'] != 'pedal' else REA / f'br_full_{tag}.wav'
        if Path(c['ref_full']).exists() and cand_full.exists():
            variants['full'] = (load(c['ref_full']), load(cand_full), None)
        # --- isolated effect through one fixed path
        gfx = REA / f'goj_fx_{tag}.wav'
        cfx = CAND / f'fx_{tag}.wav' if c['chain'] != 'pedal' else REA / f'br_fx_{tag}.wav'
        if c['chain'] == 'space':
            if 'full' in variants:
                variants['iso'] = variants['full']
        elif gfx.exists() and cfx.exists():
            gr, cr = load(gfx), load(cfx)
            k, _ = lag_ms(gr, cr); cr = shift(cr, k)
            n = min(len(gr), len(cr)); act = np.abs(gr[:n].mean(1)) > 1e-4
            pre_gain = 10 ** ((rms_db(gr[:n][act]) - rms_db(cr[:n][act])) / 20)
            if c['chain'] == 'clean_stereo':          # effects already sit after the fixed CLN amp+cab
                variants['iso'] = (gr, cr, k)
                variants['iso_match'] = (gr, cr * pre_gain, k)
            else:
                ga = run_fixed(gr, AB / f'iso_goj_{tag}.wav', amp)
                ca = run_fixed(cr, AB / f'iso_br_{tag}.wav', amp)
                cm = run_fixed(cr, AB / f'iso_br_match_{tag}.wav', amp, pre_gain)
                variants['iso'] = (ga, ca, k)
                variants['iso_match'] = (ga, cm, k)
            variants['iso_pre_gain_db'] = 20 * np.log10(pre_gain)
        row = {'chain': c['chain'], 'title': CHAINS[c['chain']]['title'], 'input': c['input'], 'ref_case': c['ref_case']}
        for v in ('full', 'iso', 'iso_match'):
            if v not in variants:
                row[v] = None; continue
            ref, cand, prelag = variants[v]
            k, corr = lag_ms(ref, cand); cand = shift(cand, k)
            met, g = compare(ref, cand)
            met.update(lag_ms=(k + (prelag or 0)) / SR * 1000, corr=corr)
            fr, fc = AB / f'{v}_A_gojira_{tag}.wav', AB / f'{v}_B_buzzrig_{tag}.wav'
            n = int(met['dur_s'] * SR)
            sf.write(fr, ref[:n].astype(np.float32), SR, subtype='FLOAT'); sf.write(fc, cand[:n].astype(np.float32), SR, subtype='FLOAT')
            met.update(file_A=str(fr), file_B=str(fc), match_gain_db=-20 * np.log10(g))
            row[v] = met
        row['iso_pre_gain_db'] = variants.get('iso_pre_gain_db')
        res.append(row)
        print(tag, *(f"{v}: ΔLUFS {row[v]['d_lufs']:+.2f} spec {row[v]['spec_rms_db_65-8k']:.2f} lag {row[v]['lag_ms']:+.2f}" for v in ('full', 'iso', 'iso_match') if row.get(v)), sep=' | ')
    json.dump(res, open(HERE / 'chains-metrics.json', 'w'), ensure_ascii=False, indent=1, default=float)
    write_tables(res)
    write_layout(res)


def write_tables(res):
    cols = ['chain', 'input', 'variant', 'dur_s', 'lag_ms', 'corr', 'lufs_ref', 'lufs_cand', 'd_lufs', 'd_rms_L', 'd_rms_R', 'd_rms_M',
            'side_mid_ref_db', 'side_mid_cand_db', 'spec_rms_db_65-8k', 'spec_low_65-250_db', 'spec_mid_250-2k_db', 'spec_high_2k-8k_db',
            'spec_worst_band', 'match_gain_db', 'worst_timecodes']
    with open(HERE / 'chains-metrics.csv', 'w', newline='') as f:
        w = csv.writer(f); w.writerow(cols)
        for r in res:
            for v in ('full', 'iso', 'iso_match'):
                m = r.get(v)
                if not m:
                    continue
                wt = '; '.join(f"{int(x['t_s'] // 60)}:{x['t_s'] % 60:04.1f} ({x['timbre_db']:.1f} dB)" for x in m['worst'])
                w.writerow([r['chain'], r['input'], v] + [f'{m[k]:.3f}' if isinstance(m.get(k), float) else m.get(k) for k in cols[3:-1]] + [wt])


def write_layout(res):
    """ab-layout.tsv for ab_reaper.lua build. Sequential regions; A/B raw and LUFS-matched; blind X/Y (key kept apart)."""
    rnd = random.Random(20261219)
    T = [('DI (сухой)', '128,128,128', 1),
         ('A · Gojira X · полная', '200,80,60', 1), ('B · BuzzRig · полная', '60,120,200', 1),
         ('A · Gojira X · полная · LUFS', '200,80,60', 0), ('B · BuzzRig · полная · LUFS', '60,120,200', 1),
         ('A · Gojira X · изолир. (фикс. тракт)', '220,140,60', 1), ('B · BuzzRig · изолир. (фикс. тракт)', '60,170,200', 1),
         ('A · Gojira X · изолир. · выравн. до усилителя', '220,140,60', 1), ('B · BuzzRig · изолир. · выравн. до усилителя', '60,170,200', 1),
         ('X', '150,150,150', 1), ('Y', '150,150,150', 1)]
    rows = [('track', n, col, str(m)) for n, col, m in T]
    key, pos, gap = [], 0.0, 3.0
    for r in res:
        full = r.get('full') or r.get('iso')
        if not full:
            continue
        dur = full['dur_s']; tag = f"{r['chain']}_{r['input']}"
        rows.append(('region', f'{pos:.3f}', f'{pos + dur:.3f}', f"{r['title']} · {r['input']}", '90,90,90'))
        rows.append(('item', 'DI (сухой)', str(IN / f"DI_{r['input']}.wav") if r['chain'] != 'clean_stereo' else str(FIX / f"pre_clean_{r['input']}.wav"),
                     f'{pos:.3f}', '0', f'{dur:.3f}', '0', f'DI {r["input"]}'))
        for v, ta, tb in (('full', 'A · Gojira X · полная', 'B · BuzzRig · полная'), ('iso', 'A · Gojira X · изолир. (фикс. тракт)', 'B · BuzzRig · изолир. (фикс. тракт)'),
                          ('iso_match', 'A · Gojira X · изолир. · выравн. до усилителя', 'B · BuzzRig · изолир. · выравн. до усилителя')):
            m = r.get(v)
            if not m:
                continue
            rows.append(('item', ta, m['file_A'], f'{pos:.3f}', '0', f'{m["dur_s"]:.3f}', '0', f'A {tag} {v}'))
            rows.append(('item', tb, m['file_B'], f'{pos:.3f}', '0', f'{m["dur_s"]:.3f}', '0', f'B {tag} {v}'))
            if v == 'full':
                gl = m['match_gain_db']
                rows.append(('item', 'A · Gojira X · полная · LUFS', m['file_A'], f'{pos:.3f}', '0', f'{dur:.3f}', '0', f'A {tag} LUFS'))
                rows.append(('item', 'B · BuzzRig · полная · LUFS', m['file_B'], f'{pos:.3f}', '0', f'{dur:.3f}', f'{gl:.2f}', f'B {tag} LUFS {gl:+.2f} dB'))
                for i, wv in enumerate(m['worst']):
                    t0 = max(0.0, wv['t_s'] - 4.0); t1 = min(dur, t0 + 12.0)
                    rows.append(('marker', f'{pos + wv["t_s"]:.3f}', f'{pos + wv["t_s"]:.3f}', f'TC{i + 1} {tag}: тембр {wv["timbre_db"]:.1f} dB, уровень {wv["level_db"]:+.1f} dB', '230,200,40'))
                    # blind excerpt: X/Y = A/B in random order, LUFS-matched, same start, 12 s
                    x_is_a = rnd.random() < 0.5
                    lab = f'BLIND {len(key) + 1:02d}'
                    rows.append(('region', f'{pos + t0:.3f}', f'{pos + t1:.3f}', lab, '40,160,90'))
                    for trk, is_a in (('X', x_is_a), ('Y', not x_is_a)):
                        rows.append(('item', trk, m['file_A'] if is_a else m['file_B'], f'{pos + t0:.3f}', f'{t0:.3f}', f'{t1 - t0:.3f}',
                                     '0' if is_a else f'{gl:.2f}', f'{trk} {lab}'))
                    key.append({'excerpt': lab, 'case': tag, 'start_s': round(pos + t0, 3), 'X': 'Gojira X' if x_is_a else 'BuzzRig',
                                'Y': 'BuzzRig' if x_is_a else 'Gojira X'})
        pos += dur + gap
    notes = ('BuzzRig vs Gojira X, SPEC-V2 §7. Слушать соло по одной дорожке (эксклюзивное соло), с одинакового места.\\n'
             'A/B: исходный уровень и выровненные по BS.1770 (≤0.2 LU, постоянная поправка на фрагмент). '
             'Изолир.: эффект Gojira / BuzzRig через один фиксированный Amp+Cab BuzzRig.\\n'
             'X/Y в регионах BLIND: случайное соответствие, ключ в blind-key.json — не открывать до записи ответов.')
    rows.append(('notes', notes))
    with open(HERE / 'ab-layout.tsv', 'w', newline='') as f:
        f.write('kind\tc2\tc3\tc4\tc5\tc6\tc7\tc8\n')
        for r in rows:
            f.write('\t'.join(r) + '\n')
    json.dump(key, open(HERE / 'blind-key.json', 'w'), ensure_ascii=False, indent=1)
    print(f'layout rows={len(rows)} blind excerpts={len(key)}')


def control():
    """null test: BuzzRig rendered in REAPER (AU/VST3, 42230, PDC compensated by the host) vs buzzrig_render."""
    rows = []
    pairs = [(REA / f'br_{f}_control_low_rhythm_A01.wav', CAND / 'full_low_rhythm_A01.wav', f'{f.upper()} low_rhythm_A01', 48000) for f in ('au', 'vst3')]
    for name, _, _ in RATE_CONTROL:
        for sr in (44100, 48000, 96000):
            pairs.append((REA / f'br_au_rate_{name}_{sr}.wav', HERE / f'rates/out/{name}_{sr}.wav', f'AU {name}', sr))
    for a, b, lab, sr in pairs:
        if not (a.exists() and b.exists()):
            rows.append([lab, sr, 'missing']); continue
        x, sa = sf.read(a, always_2d=True); y, sb = sf.read(b, always_2d=True)
        n = min(len(x), len(y)) - 4096; m = 4096
        c = fftconvolve(x[:n, 0], y[:n, 0][::-1], 'full'); mid = n - 1
        k = int(np.argmax(np.abs(c[mid - m:mid + m + 1]))) - m          # x[t] ~ y[t-k]
        xs, ys = (x[k:], y) if k >= 0 else (x, y[-k:])
        L = min(len(xs), len(ys)); d = xs[:L, :2] - ys[:L, :2]
        res = 20 * np.log10(np.sqrt(np.mean(d ** 2)) / (np.sqrt(np.mean(ys[:L, :2] ** 2)) + 1e-20) + 1e-20)
        rows.append([lab, sr, f'file_sr={sa}', f'lag_smp={-k}', f'lag_ms={-k / sr * 1000:.3f}', f'residual_db={res:.1f}', f'len_reaper={len(x)/sa:.3f}s', f'len_cli={len(y)/sb:.3f}s'])
    with open(HERE / 'reaper-control.tsv', 'w') as f:
        for r_ in rows:
            f.write('\t'.join(map(str, r_)) + '\n'); print(*r_, sep='\t')


if __name__ == '__main__':
    {'prepare': prepare, 'analyse': analyse, 'control': control}[sys.argv[1]]()
