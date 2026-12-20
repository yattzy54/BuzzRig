#!/usr/bin/env python3
"""Delay (DLY) regression: reference Gojira X renders vs build/buzzrig_render.

Python stdlib + ffmpeg (только для FLAC хвостов v1). Описание — ../fixes/delay.md, раздел «Проверка».

  python3 -I check_delay.py --scratch /private/tmp/.../dly-check [--cases REGEX] [--no-render] [--no-stability]

Метрики на кейс (импульсный вход, отсчёт от пика входа):
  first_repeat_ms  — положение максимума |x| первого повтора L и R (Ping Pong: L ≈ T, R ≈ 2T); допуск ±1 мс;
  repeat_level_db  — энергия повтора k (окно [c−0,3T; c+0,7T], c — ожидаемое время) cand − ref, k = 1..6,
                     пока эталон > −100 dB; допуск ±1 dB (только кейсы, где наш закон должен совпадать);
  silence_db       — пик выхода для L=−R с Ping Pong (эталон — цифровая тишина); допуск ≤ −120 dBFS.
Стабильность (--no-stability отключает): Feedback 100 % 60 с на реальном DI и на импульсе.
"""
from __future__ import annotations
import argparse, array, csv, math, os, re, struct, subprocess, sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
G = HERE.parent
ROOT = G.parents[1]
RUN = G / 'v2/runs/2026-12-19-v2'
REF = RUN / 'raw/reference'
RENDER = ROOT / 'build/buzzrig_render'
N_REP = 6


# ---------------------------------------------------------------- WAV I/O
def read_wav(path, max_sec=None):
    with open(path, 'rb') as f:
        d = f.read()
    assert d[:4] == b'RIFF' and d[8:12] == b'WAVE', path
    p, fmt, data = 12, None, None
    while p + 8 <= len(d):
        cid = d[p:p + 4]
        sz = struct.unpack('<I', d[p + 4:p + 8])[0]
        body = d[p + 8:p + 8 + sz]
        if cid == b'fmt ':
            tag, ch, sr, _, ba, bits = struct.unpack('<HHIIHH', body[:16])
            if tag == 0xFFFE:
                tag = struct.unpack('<H', body[24:26])[0]
            fmt = (tag, ch, sr, bits)
        elif cid == b'data':
            data = body
        p += 8 + sz + (sz & 1)
    tag, ch, sr, bits = fmt
    if max_sec:
        data = data[:int(max_sec * sr) * ch * bits // 8]
    if tag == 3 and bits == 32:
        a = array.array('f'); a.frombytes(data); a = a.tolist()
    elif tag == 1 and bits == 16:
        a = array.array('h'); a.frombytes(data); a = [x / 32768 for x in a]
    elif tag == 1 and bits == 24:
        n = len(data) // 3
        a = [int.from_bytes(data[3 * i:3 * i + 3], 'little', signed=True) / 8388608 for i in range(n)]
    elif tag == 1 and bits == 32:
        a = array.array('i'); a.frombytes(data); a = [x / 2147483648 for x in a]
    else:
        raise ValueError(f'{path}: unsupported format {fmt}')
    return sr, [a[c::ch] for c in range(ch)]


def wav_seconds(path):
    with open(path, 'rb') as f:
        d = f.read(1 << 16)
    p, sr, ba, n = 12, 48000, 4, 0
    while p + 8 <= len(d):
        cid, sz = d[p:p + 4], struct.unpack('<I', d[p + 4:p + 8])[0]
        if cid == b'fmt ':
            _, ch, sr, _, ba, _ = struct.unpack('<HHIIHH', d[p + 8:p + 24])
        if cid == b'data':
            n = sz // ba
            break
        p += 8 + sz + (sz & 1)
    return n / sr


def db(x):
    return 10 * math.log10(x) if x > 1e-30 else -300.0


# ---------------------------------------------------------------- cases
def parse_val(s):
    s = s.strip()
    m = re.match(r'^(-?[\d.]+)\s*(%|ms|BPM)?$', s)
    if m:
        v = float(m.group(1))
        return v / 100 if m.group(2) == '%' else v
    return s


def load_cases():
    """Reference cases with DLY settings (actual_formatted) from settings-all.csv / runs-tail.tsv."""
    plan = {r['case']: r for r in csv.DictReader(open(RUN / 'plan.csv'))}
    sets = {}
    with open(RUN / 'settings-all.csv') as f:
        for r in csv.DictReader(f):
            if not (r['case'].startswith(('delay_', 'stereo_delay_', 'interp_delay'))):
                continue
            idx = int(r['index'])
            if 120 <= idx <= 131:
                c = sets.setdefault(r['case'], {'bpm': float(r['BPM']), 'mode': r['input_mode'], 'p': {}})
                c['p'][idx] = parse_val(r['actual_formatted'])
    cases = []
    for name, c in sorted(sets.items()):
        ref = REF / f'{name}.wav'
        if not ref.exists() or name.endswith(('_repeat', '_r02')) or re.search(r'_A0\d$', name):
            continue
        row = plan.get(name)
        inp = row['input'] if row else None
        if inp is None:
            for t in ('stereo-plan.tsv', 'stage2-plan.tsv'):
                for line in open(RUN / t):
                    f = line.rstrip('\n').split('\t')
                    if f[0] == name:
                        inp = f[2]
        if inp is None:
            continue
        cases.append({'case': name, 'ref': str(ref), 'input': inp, 'bpm': c['bpm'], 'mode': c['mode'], 'p': c['p']})
    # v1 long tails (Ping Pong, 120 BPM, input tail.wav: impulse −6 dBFS at 0.5 s)
    for line in open(G / 'runs-tail.tsv'):
        f = line.rstrip('\n').split('\t')
        if not f[0].startswith('tail_delay_'):
            continue
        p = {}
        for kv in f[4].split(';'):
            k, _, v = kv.partition('=')
            if k.isdigit() and 120 <= int(k) <= 131:
                p[int(k)] = parse_val(v)
        cases.append({'case': f[0], 'ref': str(G / 'raw' / f'{f[0]}.flac'), 'input': str(G / 'tail.wav'),
                      'bpm': 120.0, 'mode': 'Mono', 'p': p})
    return cases


NOTE_BEATS = {'1/2': 2, '1/4D': 1.5, '1/4': 1, '1/4T': 2 / 3, '1/8D': .75, '1/8': .5, '1/8T': 1 / 3, '1/16': .25}


def our_settings(c):
    """Reference DLY settings -> our --set list, effective T (ms), comparability notes."""
    p = c['p']
    onoff = lambda v: 1 if str(v).lower() in ('on', '1', '1.0') else 0
    sync = str(p.get(130, 'Free'))
    host = sync in ('DAW', 'Tap')   # Tap in the reference = tempo param 129 (120 BPM in all cases)
    note = str(p.get(126, '1/8D'))
    bpm = c['bpm'] if sync == 'DAW' else float(p.get(129, 120.0)) if sync == 'Tap' else c['bpm']
    T = 60000.0 / bpm * NOTE_BEATS[note] if host else float(p.get(125, 400.0))
    s = ['postFxSecOn=1', 'dlyOn=1',
         f'dlyMix={100 * float(p.get(122, 1.0)):.0f}', f'dlyFb={100 * float(p.get(123, .5)):.0f}',
         f'dlyTone={10 * float(p.get(124, .5)):.1f}', f'dlyDrive={10 * float(p.get(127, 0)):.1f}',
         f'dlyPingPong={onoff(p.get(131, "off"))}', f'stereoIn={1 if c["mode"] == "Stereo" else 0}']
    if host:
        s += ['dlySync=Host', f'dlyNote={note}']
    else:
        s += ['dlySync=Free', f'dlyTime={T:.0f}']
    notes = []
    if float(p.get(127, 0)) > 0:
        notes.append('Tape Saturation: свой характер (dlyDrive), уровни — info')
    if float(p.get(128, 0)) > 0:
        notes.append('Tape Mod: нет эквивалента, уровни — info')
    if sync == 'Tap':
        notes.append('Tap: эмулируется Host при BPM из параметра 129')
    return s, T, bpm if host else 0.0, onoff(p.get(131, 'off')) == 1, notes


# ---------------------------------------------------------------- render + analysis
def render(c, scratch):
    sets, T, bpm, pp, _ = our_settings(c)
    out = Path(scratch) / f'{c["case"]}.wav'
    cmd = [str(RENDER), '--in', c['input'], '--out', str(out), '--all-off', '--compensate-latency', '--quiet']
    if bpm > 0:
        cmd += ['--bpm', f'{bpm:g}']
    for s in sets:
        cmd += ['--set', s]
    tail = 12.0 if c['case'].startswith('tail_') else max(0.0, wav_seconds(c['ref']) - wav_seconds(c['input']))
    if tail:
        cmd += ['--tail-sec', str(tail)]
    subprocess.run(cmd, check=True, capture_output=True)
    return str(out), cmd


def ref_wav(c, scratch):
    if c['ref'].endswith('.flac'):
        out = Path(scratch) / f'ref-{c["case"]}.wav'
        if not out.exists():
            subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', c['ref'], '-c:a', 'pcm_f32le', str(out)], check=True)
        return str(out)
    return c['ref']


def repeats(ch, sr, onset, T, pp, n=N_REP):
    """[(channel, k, expected_ms, peak_ms_rel_onset, energy_db)] for k = 1..n."""
    res = []
    for ci, x in enumerate(ch[:2]):
        for k in range(1, n + 1):
            mult = (2 * k - 1 if ci == 0 else 2 * k) if pp else k
            c = onset + mult * T * sr / 1000
            a, b = int(c - 0.3 * T * sr / 1000), int(c + 0.7 * T * sr / 1000)
            a, b = max(a, 0), min(b, len(x))
            if b <= a:
                res.append((ci, k, mult * T, float('nan'), -300.0)); continue
            seg = x[a:b]
            e = sum(v * v for v in seg)
            im = max(range(len(seg)), key=lambda i: abs(seg[i]))
            res.append((ci, k, mult * T, (a + im - onset) * 1000 / sr, db(e)))
    return res


def analyse(job):
    c, scratch, do_render = job
    sets, T, bpm, pp, notes = our_settings(c)
    cand = str(Path(scratch) / f'{c["case"]}.wav')
    cmd = None
    if do_render:
        cand, cmd = render(c, scratch)
    sec = 0.5 + (2 * N_REP + 2) * T / 1000 + 1.5
    sr, inp = read_wav(c['input'], max_sec=3.0)
    onset = max(range(len(inp[0])), key=lambda i: abs(inp[0][i]))
    sr_r, rr = read_wav(ref_wav(c, scratch), max_sec=onset / sr + sec)
    sr_c, cc = read_wav(cand, max_sec=onset / sr + sec)
    R = repeats(rr, sr, onset, T, pp)
    C = repeats(cc, sr, onset, T, pp)
    peak_c = max(max(abs(v) for v in x) for x in cc)
    peak_r = max(max(abs(v) for v in x) for x in rr)
    return {'case': c['case'], 'T': T, 'bpm': bpm, 'pp': pp, 'sets': sets, 'notes': notes, 'ref': R, 'cand': C,
            'peak_ref_db': 20 * math.log10(peak_r + 1e-30), 'peak_cand_db': 20 * math.log10(peak_c + 1e-30), 'cmd': cmd}


def level_comparable(r):
    name = r['case']
    if name.startswith('tail_') or name.startswith(('delay_free_', 'delay_host_')):
        return False   # «тёплый» вариант эталона (L канал / v1 хвосты), см. fixes/delay.md
    return not r['notes']


# ---------------------------------------------------------------- stability
def stability(scratch):
    """Feedback 100 %: 60 s real DI (loud) + impulse tail; peak / growth / clipping."""
    res = []
    di = Path('/Users/mamontov/Nextcloud/BuzzOuter/ReaperProjects/Hold Me Up/Media/67-GRT SOLO 1-260612_2056.wav')
    plan = {r['case']: r for r in csv.DictReader(open(RUN / 'plan.csv'))}
    if 'delay_400_A01' in plan:
        di = Path(plan['delay_400_A01']['input'])
    jobs = []
    if di.exists():
        for pp in (0, 1):
            for drive in (0, 4, 10):
                jobs.append((f'stab_di_pp{pp}_drive{drive}', str(di), 60.0, pp, drive, 0.0))
    jobs.append(('stab_imp_pp1', str(G / 'v2/inputs/synthetic/S8.wav'), 0.0, 1, 0, 0.0))
    jobs.append(('stab_imp_pp0', str(G / 'v2/inputs/synthetic/S8.wav'), 0.0, 0, 0, 0.0))
    for name, inp, tail, pp, drive, gain in jobs:
        out = Path(scratch) / f'{name}.wav'
        cmd = [str(RENDER), '--in', inp, '--out', str(out), '--all-off', '--compensate-latency', '--quiet',
               '--tail-sec', str(tail), '--set', 'postFxSecOn=1', '--set', 'dlyOn=1', '--set', 'dlyFb=100',
               '--set', 'dlyMix=50', '--set', 'dlyTone=5', '--set', f'dlyDrive={drive}', '--set', f'dlyPingPong={pp}',
               '--set', 'dlySync=Free', '--set', 'dlyTime=400', '--set', f'inputGain={gain}']
        subprocess.run(cmd, check=True, capture_output=True)
        sr, ch = read_wav(str(out))
        n = len(ch[0])
        sec_rms = []
        for s in range(0, n // sr):
            e = sum(v * v for x in ch[:2] for v in x[s * sr:(s + 1) * sr]) / (2 * sr)
            sec_rms.append(db(e))
        peak = max(max(abs(v) for v in x) for x in ch[:2])
        over = sum(1 for x in ch[:2] for v in x if abs(v) >= 1.0)
        res.append({'name': name, 'input_gain_db': gain, 'pp': pp, 'drive': drive, 'len_s': n / sr,
                    'peak_dbfs': 20 * math.log10(peak + 1e-30), 'samples_ge_0dbfs': over,
                    'rms_first10_db': max(sec_rms[:10]) if sec_rms else -300,
                    'rms_last10_db': max(sec_rms[-10:]) if sec_rms else -300, 'rms_per_s': sec_rms})
    return res


# ---------------------------------------------------------------- main
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--scratch', required=True)
    ap.add_argument('--cases', default='.')
    ap.add_argument('--no-render', action='store_true')
    ap.add_argument('--no-stability', action='store_true')
    ap.add_argument('--jobs', type=int, default=os.cpu_count() or 4)
    ap.add_argument('--out', default=None, help='CSV with per-repeat rows (default <scratch>/delay-results.csv)')
    a = ap.parse_args()
    os.makedirs(a.scratch, exist_ok=True)
    cases = [c for c in load_cases() if re.search(a.cases, c['case'])]
    with ProcessPoolExecutor(a.jobs) as ex:
        results = list(ex.map(analyse, [(c, a.scratch, not a.no_render) for c in cases]))
    rows, fails = [], []
    for r in results:
        comp = level_comparable(r)
        for (ci, k, exp, tr, er), (_, _, _, tc, ec) in zip(r['ref'], r['cand']):
            chn = 'LR'[ci]
            if k == 1 and er > -150:
                d = tc - tr
                ok = abs(d) <= 1.0
                rows.append([r['case'], chn, k, 'first_repeat_ms', f'{tr:.3f}', f'{tc:.3f}', f'{d:+.3f}', '±1', 'PASS' if ok else 'FAIL'])
                if not ok: fails.append((r['case'], chn, 'first_repeat_ms', d))
            if er > -100:
                d = ec - er
                ok = abs(d) <= 1.0
                rows.append([r['case'], chn, k, 'repeat_level_db', f'{er:.2f}', f'{ec:.2f}', f'{d:+.2f}', '±1' if comp else 'info',
                             ('PASS' if ok else 'FAIL') if comp else ''])
                if comp and not ok: fails.append((r['case'], chn, f'repeat_level_db k={k}', d))
        if r['case'] == 'stereo_delay_anti':
            ok = r['peak_cand_db'] <= -120
            rows.append([r['case'], 'LR', 0, 'silence_db', f'{r["peak_ref_db"]:.1f}', f'{r["peak_cand_db"]:.1f}', '', '≤−120', 'PASS' if ok else 'FAIL'])
            if not ok: fails.append((r['case'], 'LR', 'silence_db', r['peak_cand_db']))
    out = a.out or os.path.join(a.scratch, 'delay-results.csv')
    with open(out, 'w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['case', 'channel', 'repeat', 'metric', 'reference', 'candidate', 'delta', 'tolerance', 'pass'])
        w.writerows(rows)
    # summary
    fr = [abs(float(x[6])) for x in rows if x[3] == 'first_repeat_ms']
    lv = [abs(float(x[6])) for x in rows if x[3] == 'repeat_level_db' and x[7] == '±1']
    li = [abs(float(x[6])) for x in rows if x[3] == 'repeat_level_db' and x[7] == 'info']
    med = lambda v: sorted(v)[len(v) // 2] if v else float('nan')
    print(f'cases {len(results)}; first_repeat |Δ| max {max(fr, default=float("nan")):.3f} ms (n={len(fr)}); '
          f'levels (active) |Δ| median {med(lv):.2f} max {max(lv, default=float("nan")):.2f} dB (n={len(lv)}); '
          f'levels (info) median {med(li):.2f} max {max(li, default=float("nan")):.2f} dB (n={len(li)})')
    for f_ in fails:
        print('FAIL', *f_)
    if not a.no_stability:
        st = stability(a.scratch)
        with open(os.path.join(a.scratch, 'delay-stability.csv'), 'w', newline='') as f:
            w = csv.writer(f)
            w.writerow(['name', 'input_gain_db', 'pingpong', 'drive', 'len_s', 'peak_dbfs', 'samples_ge_0dbfs', 'max_rms_first10s_db', 'max_rms_last10s_db'])
            for s in st:
                w.writerow([s['name'], s['input_gain_db'], s['pp'], s['drive'], f'{s["len_s"]:.1f}', f'{s["peak_dbfs"]:.2f}',
                            s['samples_ge_0dbfs'], f'{s["rms_first10_db"]:.2f}', f'{s["rms_last10_db"]:.2f}'])
                print(f'STAB {s["name"]}: peak {s["peak_dbfs"]:.2f} dBFS, ≥0 dBFS {s["samples_ge_0dbfs"]}, '
                      f'RMS max first 10 s {s["rms_first10_db"]:.1f}, last 10 s {s["rms_last10_db"]:.1f} dB')
    print('results:', out)
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
