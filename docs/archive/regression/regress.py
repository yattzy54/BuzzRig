#!/usr/bin/env python3
"""Regression harness: reference (Gojira X V2 renders) vs candidate renderer.

Usage (see README.md):
  python3 -I regress.py --block Transpose --backend pitch --formant 65 --label baseline-f65
Python stdlib + ffmpeg only. Reuses ../analyze.py (decode, rms, db, segment, peak_metrics, fft).
"""
from __future__ import annotations
import argparse, csv, datetime, hashlib, inspect, json, math, os, re, shutil, statistics, struct, subprocess, sys, tempfile
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent            # docs/gojira-measurements/regression
G = HERE.parent                                     # docs/gojira-measurements
ROOT = G.parents[1]                                 # project root
RUN = G / 'v2/runs/2026-12-19-v2'
SYN = G / 'v2/inputs/synthetic'
SR = 48000


# ---------------------------------------------------------------- FFT helper lib
def _fft_lib() -> str:
    cands = [os.environ.get('GOJIRA_FFT_LIB', ''), '/tmp/gojira-analysis.dylib',
             str(Path(tempfile.gettempdir()) / 'gojira-analysis.dylib')]
    for c in cands:
        if c and Path(c).exists():
            return c
    out = cands[-1]
    subprocess.run(['c++', '-O2', '-std=c++17', '-shared', '-fPIC', '-o', out, str(G / 'analysis_fft.cpp')], check=True)
    return out


os.environ['GOJIRA_FFT_LIB'] = _fft_lib()
sys.path.insert(0, str(G))
sys.path.insert(0, str(HERE))
sys.dont_write_bytecode = True
import analyze as A  # noqa: E402
import check_delay as CD  # noqa: E402


# ---------------------------------------------------------------- data loading
def read_csv(path, delim=','):
    with open(path, newline='') as f:
        return list(csv.DictReader(f, delimiter=delim))


def load_plan():
    rows = [r for r in read_csv(RUN / 'plan.csv') if r['status'] == 'ok']
    for r in rows:
        r['params'] = {int(k): float(v) for k, v in (p.split('=', 1) for p in r['requested_parameters'].split(';') if '=' in p)}
    return rows


def load_settings(cases):
    """case -> index -> (normalized or None, formatted)."""
    out = {}
    with open(RUN / 'settings-all.csv', newline='') as f:
        for r in csv.DictReader(f):
            if r['case'] in cases:
                n = float(r['requested_normalized']) if r['requested_normalized'] else None
                out.setdefault(r['case'], {})[int(r['index'])] = (n, r['actual_formatted'])
    return out


def load_mapping():
    return read_csv(HERE / 'mapping.csv')


def load_tolerances(block):
    return {(t['metric'], t['scope'], t['band_min_hz'], t['band_max_hz']): t for t in read_csv(HERE / 'tolerances.csv') if t['block'] == block}


def segments(stem):
    """Tone segments of a synthetic input: list of (start_s, end_s, hz)."""
    out = []
    for r in read_csv(SYN / 'segments.csv'):
        m = re.match(r'\[([\d.]+)\]', r['description'])
        if r['input'] == stem and m:
            out.append((int(r['start_sample']) / SR, int(r['end_sample']) / SR, float(m.group(1))))
    return out


# ---------------------------------------------------------------- parameter mapping
_SAFE = {'min': min, 'max': max, 'int': int, 'round': round, 'abs': abs, 'None': None}


def physical(row, norm, formatted):
    """Reference normalized/formatted -> physical value per mapping row."""
    sc = row['ref_scale']
    if sc == 'linear':
        return float(row['ref_min']) + (float(row['ref_max']) - float(row['ref_min'])) * norm
    if sc == 'bool':
        return 1 if norm >= 0.5 else 0
    if sc == 'choice':
        return int(round(norm * (len(row['ref_unit'].split('|')) - 1)))
    if sc == 'formatted':
        m = re.search(r'[-+]?\d+(\.\d+)?', formatted or '')
        if not m:
            return None
        v = float(m.group(0))
        return v * 1000 if 'kHz' in formatted else v
    return None


def map_case(case_row, settings, mapping):
    """-> (dict our_id -> value, list of notes for unmapped params)."""
    s = settings.get(case_row['case'], {})
    amp = (s.get(34) or (None, ''))[1]
    out, notes = {}, []
    for m in mapping:
        if not m['ref_index'] or m['ref_scale'] == 'fixed':
            continue
        idx = int(m['ref_index'])
        if idx not in case_row['params']:
            continue
        if m['condition'] and m['condition'].split('=')[1] != amp:
            continue
        if not m['our_id'] or not m['our_expr']:
            notes.append(f"{idx} {m['ref_name']}: нет эквивалента")
            continue
        v = physical(m, case_row['params'][idx], (s.get(idx) or (None, ''))[1])
        val = eval(m['our_expr'], {'__builtins__': {}}, dict(_SAFE, v=v))  # noqa: S307 (own table)
        if val is not None:
            out[m['our_id']] = round(val, 6) if isinstance(val, float) else val
    for m in mapping:
        if m['ref_scale'] == 'fixed':
            out.setdefault(m['our_id'], (1 if case_row['mode'] == 'Stereo' else 0) if m['our_expr'] == 'input_mode' else float(m['our_expr']))
    cab = out.pop('_cab_preset', None)   # Gojira «Cab Type» (58): no parameter on our side -> built-in IR preset via CLI
    if cab is not None:
        if out.get('ampCabLink') and 'ampChannel' in out:   # linked: Gojira cab follows Amp Type
            cab = out['ampChannel']
        k = max(0, min(2, int(cab)))
        out['_extra_args'] = list(out.get('_extra_args') or []) + ['--cab-preset', f'A={k}', '--cab-preset', f'B={k}']
    return out, notes


# ---------------------------------------------------------------- audio helpers
def channels(src) -> int:
    out = subprocess.run(['ffprobe', '-v', 'error', '-select_streams', 'a:0', '-show_entries', 'stream=channels', '-of', 'csv=p=0', str(src)],
                         capture_output=True, text=True).stdout.strip()
    return int(out or 2)


def upmix_filter(src):
    """ffmpeg -ac 2 spreads a mono file at −3 dB per channel (center mix level); REAPER plays a mono item at 0 dB
    on both channels. Duplicate the channel explicitly instead."""
    return ['-af', 'pan=stereo|c0=c0|c1=c0'] if channels(src) == 1 else ['-ac', '2']


def decode_first(path):
    """First channel at unity gain as array('f') (A.decode upmixes mono files at −3 dB)."""
    import array
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', str(path), '-af', 'pan=mono|c0=c0', '-ar', str(SR), '-f', 'f32le', '-'],
                         capture_output=True, check=True).stdout
    a = array.array('f')
    a.frombytes(raw)
    return a


def to_float_wav(src: Path, dest: Path) -> Path:
    if dest.exists():
        return dest
    raw = subprocess.check_output(['ffmpeg', '-v', 'error', '-i', str(src), '-ar', str(SR)] + upmix_filter(src) + ['-f', 'f32le', '-'])
    tmp = dest.with_suffix('.part')
    with tmp.open('wb') as f:
        f.write(struct.pack('<4sI4s4sIHHIIHH4sI', b'RIFF', 36 + len(raw), b'WAVE', b'fmt ', 16, 3, 2, SR, SR * 8, 8, 32, b'data', len(raw)))
        f.write(raw)
    tmp.rename(dest)
    return dest


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for chunk in iter(lambda: f.read(1 << 20), b''):
            h.update(chunk)
    return h.hexdigest()


# ---------------------------------------------------------------- backends
class Unsupported(Exception):
    pass


class PitchBackend:
    """build/pitch_cli: PolyPitchEngine only (Transpose). Latency is trimmed by the CLI."""
    name = 'pitch'
    binary = ROOT / 'build/pitch_cli'

    def __init__(self, args):
        self.args = args

    def available(self):
        return self.binary.exists(), f'{self.binary} не найден (cmake --build build --target pitch_cli)'

    def variants(self):
        return [{'mode': m, 'formant': f, 'chug': self.args.chug, 'mix': self.args.mix}
                for m in self.args.modes.split(',') for f in self.args.formant.split(',')]

    def render(self, block, inp, out, ours, variant):
        if block != 'Transpose':
            raise Unsupported(f'pitch backend поддерживает только Transpose, не {block}')
        st = ours.get('transpose', 0)
        cmd = [str(self.binary), str(inp), str(out), f'{st:g}', variant['mode'], str(variant['formant']), str(variant['mix']), str(variant['chug'])]
        subprocess.run(cmd, check=True, capture_output=True)
        return cmd


class PluginBackend:
    """build/buzzrig_render: whole ArchetypeT3KProcessor offline. Values passed as plain (our units)."""
    name = 'plugin'
    binary = Path(os.environ.get('BUZZRIG_RENDER', str(ROOT / 'build/buzzrig_render')))  # env: свой бинарник (параллельные агенты)

    def __init__(self, args):
        self.args = args
        self.known = None
        tsv = HERE / 'plugin-params.tsv'
        if tsv.exists():
            rows = read_csv(tsv, '\t')
            key = next((k for k in (rows[0].keys() if rows else []) if k.lower() in ('id', 'param_id', 'paramid')), None)
            if key:
                self.known = {r[key] for r in rows}
        elif self.binary.exists():  # fall back to the renderer's own parameter dump
            try:
                out = subprocess.run([str(self.binary), '--print-params'], capture_output=True, text=True, timeout=60).stdout
                rows = list(csv.DictReader(out.splitlines(), delimiter='\t'))
                key = next((k for k in (rows[0].keys() if rows else []) if k.lower() in ('id', 'param_id', 'paramid')), None)
                self.known = {r[key] for r in rows} if key else None
            except (OSError, subprocess.SubprocessError):
                self.known = None

    def available(self):
        return self.binary.exists(), f'{self.binary} ещё не собран (другой агент) — backend пропущен'

    def variants(self):
        return [{'mode': 'plugin', 'formant': '', 'chug': self.args.chug, 'mix': ''}]

    def render(self, block, inp, out, ours, variant):
        ours = dict(ours)
        bpm = ours.pop('_bpm', 0)
        tail_override = ours.pop('_tail_sec', None)
        tail_sec = max(float(self.args.tail_sec), float(tail_override)) if tail_override is not None else float(self.args.tail_sec)
        extra_args = list(ours.pop('_extra_args', None) or [])  # coverage blocks: --cab-preset, --alloc-check
        ours['chug'] = variant['chug']
        cmd = [str(self.binary), '--in', str(inp), '--out', str(out), '--all-off', '--block', str(self.args.block_size),
               '--tail-sec', f'{tail_sec:g}', '--compensate-latency', '--quiet']
        if bpm and float(bpm) > 0:
            cmd += ['--bpm', f'{float(bpm):g}']
        for k, v in ours.items():
            if k.startswith('_'):
                continue
            if self.known is not None and k not in self.known:
                continue
            cmd += ['--set', f'{k}={v:g}' if isinstance(v, (int, float)) else f'{k}={v}']
        for s in self.args.set or []:
            cmd += ['--set', s]
        cmd += extra_args
        r = subprocess.run(cmd, check=True, capture_output=True)
        if extra_args:
            Path(str(out) + '.log').write_bytes(r.stdout)
        return cmd


class SpliceBackend:
    """splice_cli: SplicePitchEngine (stage 1N, low-latency time-domain). Latency trimmed by the CLI.
    Variants = sets of engine options from --splice-args (';'-separated sets, space-separated key=value)."""
    name = 'splice'
    binary = Path(os.environ.get('SPLICE_CLI', str(ROOT / 'build/splice_cli')))

    def __init__(self, args):
        self.args = args
        if getattr(args, 'splice_bin', None):
            self.binary = Path(args.splice_bin)

    def available(self):
        return self.binary.exists(), f'{self.binary} не найден (cmake --build build --target splice_cli или --splice-bin)'

    def variants(self):
        sets = [v.strip() for v in (self.args.splice_args or '').split(';')] or ['']
        return [{'mode': 'splice' + ('-' + v.replace(' ', '_') if v else ''), 'formant': 0, 'chug': 0, 'mix': self.args.mix, 'opts': v} for v in sets]

    def render(self, block, inp, out, ours, variant):
        if block != 'Transpose':
            raise Unsupported(f'splice backend поддерживает только Transpose, не {block}')
        st = ours.get('transpose', 0)
        cmd = [str(self.binary), str(inp), str(out), f'{st:g}', f"mix={variant['mix']}"] + variant['opts'].split()
        subprocess.run(cmd, check=True, capture_output=True)
        return cmd


BACKENDS = {'pitch': PitchBackend, 'plugin': PluginBackend, 'splice': SpliceBackend}


# ---------------------------------------------------------------- tolerance checks
def check(rule, limit, ref, cand):
    """-> (delta, pass or '' when informational)."""
    if ref is None or cand is None or (isinstance(cand, float) and math.isnan(cand)):
        return None, False
    if rule == 'abs_delta_le':
        d = cand - ref
        return d, abs(d) <= limit
    if rule == 'delta_le':
        d = cand - ref
        return d, d <= limit
    if rule == 'abs_cand_le_max_ref':
        return abs(cand) - abs(ref), abs(cand) <= max(limit, abs(ref))
    if rule == 'value_le':
        return (cand - ref) if ref is not None else None, cand <= limit
    if rule == 'rel_delta_le':
        d = 100 * (cand - ref) / ref if ref else float('inf')
        return d, abs(d) <= limit
    return (cand - ref), ''


def tol_text(t):
    if not t:
        return ''
    lim = t['limit']
    sym = {'abs_delta_le': f'|Δ|≤{lim}', 'delta_le': f'Δ≤{lim}', 'abs_cand_le_max_ref': f'|cand|≤max({lim},|ref|)',
           'value_le': f'≤{lim}', 'rel_delta_le': f'|Δ%|≤{lim}'}.get(t['rule'], lim)
    band = f" [{t['band_min_hz']}–{t['band_max_hz']} Hz]" if t['band_min_hz'] else ''
    return f"{sym}{band}{' (info)' if t['status'] != 'active' else ''}"


# ---------------------------------------------------------------- blocks
LONG_L, LONG_N = 48000, 65536
_LONG_WIN = [.5 - .5 * math.cos(2 * math.pi * i / (LONG_L - 1)) for i in range(LONG_L)]


def long_peak_hz(x, start):
    """1-s Hann window, FFT 65536, parabolic peak (same as v2/long_pitch.py)."""
    s = x[round(start * SR):round(start * SR) + LONG_L]
    if len(s) < LONG_L:
        return 0.0
    z = A.fft([v * w for v, w in zip(s, _LONG_WIN)] + [0.] * (LONG_N - LONG_L))
    p = [abs(v) ** 2 for v in z[:LONG_N // 2]]
    k = max(range(2, len(p) - 1), key=p.__getitem__)
    a, b, c = (math.log(max(p[j], 1e-30)) for j in (k - 1, k, k + 1))
    off = .5 * (a - c) / (a - 2 * b + c) if a - 2 * b + c else 0
    return (k + off) * SR / LONG_N


def transpose_tone_metrics(path, stem, st):
    """Per-tone raw metrics of one WAV: list of dicts (hz, expected, rms, cents, residual)."""
    l, _ = A.decode(path)
    res = []
    for t0, _t1, hz in segments(stem):
        s = t0 + .3
        exp = hz * 2 ** (st / 12)
        f = long_peak_hz(l, s)
        _pk, _pdb, resid = A.peak_metrics(l, s)
        res.append({'hz': hz, 'expected': exp, 'rms': A.db(A.rms(A.segment(l, s, s + 1))),
                    'cents': 1200 * math.log2(f / exp) if f > 0 else float('nan'), 'residual': resid})
    return res


class TransposeBlock:
    name = 'Transpose'
    default_cases = r'^tr_[+-]\d\d$'   # 25 intervals on S2_-18

    @staticmethod
    def applicable(row):
        return Path(row['input']).stem.startswith('S2_') and 4 in row['params']

    @staticmethod
    def ref_metrics(case, inp, ours):
        return transpose_tone_metrics(RUN / 'raw/reference' / f'{case}.wav', Path(inp).stem, ours['transpose'])

    @staticmethod
    def cand_metrics(path, inp, ours):
        return transpose_tone_metrics(path, Path(inp).stem, ours['transpose'])

    @staticmethod
    def compare(ref, cand, tol):
        rows = []
        for r, c in zip(ref, cand):
            band = 'in' if 82 <= r['hz'] <= 3520 else 'low'
            t_rms = tol[('rms_db', 'point', '82', '3520')] if band == 'in' else tol[('rms_db', 'point', '20', '81.9')]
            for metric, t, key in (('rms_db', t_rms, 'rms'), ('pitch_cents', tol[('pitch_cents', 'point', '20', '20000')], 'cents'),
                                   ('residual_db', tol[('residual_db', 'point', '20', '20000')], 'residual')):
                d, ok = check(t['rule'], float(t['limit']), r[key], c[key])
                rows.append({'point': f"{r['hz']:g}Hz", 'hz': r['hz'], 'metric': metric, 'reference': r[key], 'candidate': c[key],
                             'delta': d, 'tolerance': tol_text(t), 'pass': ok if t['status'] == 'active' else ''})
        return rows

    @staticmethod
    def aggregate(rows, tol):
        def vals(metric, lo, hi, f):
            return [f(r) for r in rows if r['metric'] == metric and lo <= r['hz'] <= hi and r['delta'] is not None]
        rms_in = vals('rms_db', 82, 3520, lambda r: abs(r['delta']))
        rms_all = vals('rms_db', 0, 1e9, lambda r: abs(r['delta']))
        cents = vals('pitch_cents', 0, 1e9, lambda r: abs(r['candidate']))
        cents_ref = vals('pitch_cents', 0, 1e9, lambda r: abs(r['reference']))
        cents_low = vals('pitch_cents', 0, 81.9, lambda r: abs(r['candidate']))
        cents_low_ref = vals('pitch_cents', 0, 81.9, lambda r: abs(r['reference']))
        res_d = vals('residual_db', 0, 1e9, lambda r: r['delta'])
        res_ref = vals('residual_db', 0, 1e9, lambda r: r['reference'])
        res_c = vals('residual_db', 0, 1e9, lambda r: r['candidate'])
        med = lambda v: statistics.median(v) if v else float('nan')  # noqa: E731
        mx = lambda v: max(v) if v else float('nan')  # noqa: E731
        spec = [
            ('rms_abs_delta_median', ('82', '3520'), None, med(rms_in)),
            ('rms_abs_delta_max', ('82', '3520'), None, mx(rms_in)),
            ('rms_abs_delta_median_all', ('20', '20000'), None, med(rms_all)),
            ('rms_abs_delta_max_all', ('20', '20000'), None, mx(rms_all)),
            ('pitch_abs_cents_max', ('20', '20000'), mx(cents_ref), mx(cents)),
            ('pitch_abs_cents_max_low', ('20', '81.9'), mx(cents_low_ref), mx(cents_low)),
            ('pitch_abs_cents_median', ('20', '20000'), med(cents_ref), med(cents)),
            ('residual_delta_median', ('20', '20000'), med(res_ref), med(res_c)),
        ]
        out = []
        for metric, (lo, hi), ref, val in spec:
            t = tol[(metric, 'aggregate', lo, hi)]
            judged = med(res_d) if metric == 'residual_delta_median' else val
            ok = (judged <= float(t['limit'])) if t['rule'] == 'value_le' and not math.isnan(judged) else ''
            out.append({'point': '*', 'hz': '', 'metric': metric, 'reference': ref, 'candidate': val,
                        'delta': judged if metric == 'residual_delta_median' else (val - ref if ref is not None else None),
                        'tolerance': tol_text(t), 'pass': ok if t['status'] == 'active' else ''})
        return out


# ---------------------------------------------------------------- TransposeDI: dynamic metrics on real DI / transients
# Small C helper (HPF biquad, sliding RMS, Welch PSD); compiled once into $REGRESS_SCRATCH or the temp dir.
DI_C_SRC = r'''
#include <math.h>
#include <stdlib.h>
void biquad(float* x, int n, double b0, double b1, double b2, double a1, double a2) {
    double z1 = 0, z2 = 0;
    for (int i = 0; i < n; ++i) { double in = x[i], y = b0 * in + z1; z1 = b1 * in - a1 * y + z2; z2 = b2 * in - a2 * y; x[i] = (float)y; }
}
/* out[k] = sqrt(mean(x[a..a+win)^2)), a = k*hop + off (clamped to the signal, zero outside) */
void env_rms(const float* x, int n, int win, int hop, int off, double* out, int nout) {
    for (int k = 0; k < nout; ++k) {
        long a = (long)k * hop + off; double s = 0;
        for (long i = a; i < a + win; ++i) if (i >= 0 && i < n) s += (double)x[i] * x[i];
        out[k] = sqrt(s / win);
    }
}
static void fft(double* re, double* im, int n) {
    for (int i = 1, j = 0; i < n; ++i) { int bit = n >> 1; while (j & bit) { j ^= bit; bit >>= 1; } j ^= bit;
        if (i < j) { double t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; } }
    for (int m = 2; m <= n; m <<= 1) { double ang = -2 * M_PI / m;
        for (int s = 0; s < n; s += m) for (int k = 0; k < m / 2; ++k) {
            double wr = cos(ang * k), wi = sin(ang * k), br = re[s+k+m/2] * wr - im[s+k+m/2] * wi, bi = re[s+k+m/2] * wi + im[s+k+m/2] * wr;
            re[s+k+m/2] = re[s+k] - br; im[s+k+m/2] = im[s+k] - bi; re[s+k] += br; im[s+k] += bi; } }
}
/* mean |X|^2 of Hann frames (nfft, hop), psd[0..nfft/2]; returns number of frames */
int welch(const float* x, int n, int nfft, int hop, double* psd) {
    double* re = malloc(sizeof(double) * nfft); double* im = malloc(sizeof(double) * nfft); int frames = 0;
    for (int k = 0; k <= nfft / 2; ++k) psd[k] = 0;
    for (long a = 0; a + nfft <= n; a += hop, ++frames) {
        for (int i = 0; i < nfft; ++i) { re[i] = x[a + i] * (0.5 - 0.5 * cos(2 * M_PI * i / (nfft - 1))); im[i] = 0; }
        fft(re, im, nfft);
        for (int k = 0; k <= nfft / 2; ++k) psd[k] += re[k] * re[k] + im[k] * im[k];
    }
    for (int k = 0; k <= nfft / 2; ++k) psd[k] /= frames > 0 ? frames : 1;
    free(re); free(im); return frames;
}
'''
_DI_LIB = None


def di_lib():
    global _DI_LIB
    if _DI_LIB is None:
        import ctypes
        tag = hashlib.sha256(DI_C_SRC.encode()).hexdigest()[:12]
        d = Path(os.environ.get('REGRESS_SCRATCH') or tempfile.gettempdir())
        d.mkdir(parents=True, exist_ok=True)
        lib = d / f'gojira-di-{tag}.dylib'
        if not lib.exists():
            src = d / f'gojira-di-{tag}.c'
            src.write_text(DI_C_SRC)
            tmp = lib.with_suffix(f'.{os.getpid()}.part')
            subprocess.run(['cc', '-O2', '-shared', '-fPIC', '-o', str(tmp), str(src), '-lm'], check=True)
            tmp.rename(lib)
        L = ctypes.CDLL(str(lib))
        fp, dp, i, d_ = ctypes.POINTER(ctypes.c_float), ctypes.POINTER(ctypes.c_double), ctypes.c_int, ctypes.c_double
        L.biquad.argtypes = [fp, i, d_, d_, d_, d_, d_]
        L.env_rms.argtypes = [fp, i, i, i, i, dp, i]
        L.welch.argtypes = [fp, i, i, i, dp]
        L.welch.restype = i
        _DI_LIB = (L, ctypes)
    return _DI_LIB


DI_VERSION = 5          # bump when feature extraction changes (invalidates the cache)
DI_HOP = 48             # 1 ms
DI_HF_HZ = 1000.0       # HPF for the attack envelope (4th-order Butterworth)
DI_HF_WIN = 192         # 4 ms RMS window of the HF envelope
DI_ENV_WIN = 240        # 5 ms broadband RMS window for ripple
DI_NFFT = 16384
DI_BANDS = [63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500]


def _hpf(x, fc):
    """4th-order Butterworth HPF (two RBJ biquads, Q 0.5412 / 1.3066), in place on array('f')."""
    L, ct = di_lib()
    buf = (ct.c_float * len(x)).from_buffer(x)
    for q in (0.5411961, 1.3065630):
        w = 2 * math.pi * fc / SR
        al = math.sin(w) / (2 * q)
        cw = math.cos(w)
        a0 = 1 + al
        L.biquad(buf, len(x), (1 + cw) / 2 / a0, -(1 + cw) / a0, (1 + cw) / 2 / a0, -2 * cw / a0, (1 - al) / a0)
    return x


def _env(x, win, hop, off, nout):
    L, ct = di_lib()
    out = (ct.c_double * nout)()
    L.env_rms((ct.c_float * len(x)).from_buffer(x), len(x), win, hop, off, out, nout)
    return list(out)


def _bands(x):
    L, ct = di_lib()
    psd = (ct.c_double * (DI_NFFT // 2 + 1))()
    L.welch((ct.c_float * len(x)).from_buffer(x), len(x), DI_NFFT, DI_NFFT // 2, psd)
    out = []
    for fc in DI_BANDS:
        lo, hi = fc * 2 ** (-1 / 6), fc * 2 ** (1 / 6)
        p = sum(psd[k] for k in range(int(lo * DI_NFFT / SR) + 1, int(hi * DI_NFFT / SR) + 1))
        out.append(10 * math.log10(max(p, 1e-30)))
    return out


def di_features(path):
    """Envelopes of the L channel at 1 ms hop: hf_db (HPF 1 kHz, 4 ms RMS, dB), env5 (5 ms RMS, linear),
    pow_ms (mean square of each 1 ms block), bands (long-term 1/3-octave power, dB). Cached on disk."""
    import array
    st = os.stat(path)
    key = hashlib.sha256(f'{Path(path).resolve()}|{st.st_size}|{st.st_mtime_ns}|{DI_VERSION}'.encode()).hexdigest()[:20]
    cdir = Path(os.environ.get('REGRESS_SCRATCH') or tempfile.gettempdir()) / 'di-feat-cache'
    cf = cdir / f'{key}.json'
    if cf.exists():
        return json.loads(cf.read_text())
    x = decode_first(path)
    n = len(x)
    nms = n // DI_HOP
    env5 = _env(x, DI_ENV_WIN, DI_HOP, -DI_ENV_WIN // 2, nms)
    pow_ms = [v * v for v in _env(x, DI_HOP, DI_HOP, 0, nms)]
    bands = _bands(x)
    h = _hpf(array.array('f', x), DI_HF_HZ)
    hf_db = [20 * math.log10(max(v, 1e-6)) for v in _env(h, DI_HF_WIN, DI_HOP, -DI_HF_WIN // 2, nms)]
    bb_db = [20 * math.log10(max(v, 1e-6)) for v in _env(x, DI_HF_WIN, DI_HOP, -DI_HF_WIN // 2, nms)]
    f = {'n': n, 'hf_db': [round(v, 3) for v in hf_db], 'bb_db': [round(v, 3) for v in bb_db], 'env5': env5, 'pow_ms': pow_ms, 'bands': bands}
    cdir.mkdir(parents=True, exist_ok=True)
    tmp = cf.with_suffix(f'.{os.getpid()}.part')
    tmp.write_text(json.dumps(f))
    tmp.rename(cf)
    return f


def _rise(hf_db, u, look_ms=10):
    return hf_db[u] - min(hf_db[u - look_ms:u])


def di_onsets(hf_db, rise_db=10.0, look_ms=10, gap_ms=60, below_peak_db=45.0, iso_ms=55, iso_rise_db=6.0):
    """Onsets on the INPUT: 1 ms frames where the HF envelope rises ≥ rise_db over the previous look_ms
    and is within below_peak_db of the file's HF maximum (and > −70 dBFS). Onset time = first frame
    of the rise that exceeds the pre-onset minimum by 3 dB; one onset per gap_ms. Only isolated onsets
    are kept: no further rise ≥ iso_rise_db in [onset+12, onset+iso_ms] ms (otherwise the envelope
    cross-correlation can lock onto the next attack)."""
    top = max(hf_db) if hf_db else -120
    floor = max(-70.0, top - below_peak_db)
    out, last = [], -10 ** 9
    t = look_ms
    while t < len(hf_db) - 50:
        pre = min(hf_db[t - look_ms:t])
        if hf_db[t] >= floor and hf_db[t] - pre >= rise_db and t - last >= gap_ms:
            s = t
            while s > t - look_ms and hf_db[s - 1] > pre + 3:
                s -= 1
            if all(_rise(hf_db, u, look_ms) < iso_rise_db for u in range(s + 12, min(s + iso_ms, len(hf_db)))):
                out.append(s)
            last = t
            t += gap_ms
            continue
        t += 1
    return out


def _corr(a, b):
    ma, mb = sum(a) / len(a), sum(b) / len(b)
    sa = sum((v - ma) ** 2 for v in a)
    sb = sum((v - mb) ** 2 for v in b)
    if sa <= 1e-9 or sb <= 1e-9:
        return 0.0
    return sum((u - ma) * (v - mb) for u, v in zip(a, b)) / math.sqrt(sa * sb)


DI_LAG_MIN, DI_LAG_MAX = -2, 40       # ms, search range of the attack delay
DI_PRE, DI_POST = 10, 15              # ms, envelope slice around the onset for the cross-correlation
DI_MIN_CORR = 0.6


def attack_delay(inp_db, out_db, o):
    """Lag (ms, parabolic) of the EARLIEST local maximum of the correlation of the clipped HF dB envelopes
    that reaches max(DI_MIN_CORR, 0.85·global max). Earliest, because a splice shifter (the reference too)
    may repeat a short attack one fragment later with equal energy. Returns (lag, corr) or (None, corr)."""
    if o - DI_PRE + DI_LAG_MIN < 0 or o + DI_POST + DI_LAG_MAX >= len(out_db) or o + DI_POST >= len(inp_db):
        return None, 0.0
    u = inp_db[o - DI_PRE:o + DI_POST]
    fl = max(u) - 40
    u = [max(v, fl) for v in u]
    cs = []
    for L in range(DI_LAG_MIN, DI_LAG_MAX + 1):
        v = out_db[o - DI_PRE + L:o + DI_POST + L]
        fv = max(v) - 40
        cs.append(_corr(u, [max(w, fv) for w in v]))
    cmax = max(cs)
    thr = max(DI_MIN_CORR, 0.85 * cmax)
    k = next((i for i in range(1, len(cs) - 1) if cs[i] >= thr and cs[i] >= cs[i - 1] and cs[i] >= cs[i + 1]), None)
    if k is None:
        return None, cmax
    a, b, c = cs[k - 1], cs[k], cs[k + 1]
    off = .5 * (a - c) / (a - 2 * b + c) if a - 2 * b + c else 0
    return DI_LAG_MIN + k + off, cs[k]


def attack_front(inp_db, out_db, o, rise_min=6.0):
    """Energy-front cross-check: first crossing of the midpoint (dB) between the pre-onset level
    (median of [o−12, o−2) ms) and the peak; output peak searched in [o−2, o+45] ms. Returns ms or None."""
    def cross(x, a, b, peak_hi):
        if a - 12 < 0 or peak_hi >= len(x):
            return None
        pre = statistics.median(x[a - 12:a - 2])
        pk = max(x[a:peak_hi])
        if pk - pre < rise_min:
            return None
        thr = pre + 0.5 * (pk - pre)
        for t in range(a, b):
            if x[t] >= thr:
                return t - 1 + (thr - x[t - 1]) / (x[t] - x[t - 1]) if x[t] > x[t - 1] else float(t)
        return None
    ti = cross(inp_db, o, o + 15, o + 15)
    to = cross(out_db, o - 2, o + 45, o + 45)
    return None if ti is None or to is None else to - ti


def dip_depth(x, a, b):
    """Deepest hole in x[a:b] (dB): max over j of min(max before j, max after j) − x[j]."""
    if a < 0 or b > len(x) or b - a < 3:
        return 0.0
    seg = x[a:b]
    pre, run = [], -1e9
    for v in seg:
        run = max(run, v)
        pre.append(run)
    post, run = [0.0] * len(seg), -1e9
    for i in range(len(seg) - 1, -1, -1):
        run = max(run, seg[i])
        post[i] = run
    return max(min(pre[j], post[j]) - seg[j] for j in range(len(seg)))


DI_DIP_DB = 12.0


def reattacks(db_env, t0, lo=5, hi=40, rise=3.0):
    """Extra envelope peaks in [t0+lo, t0+hi] ms: local maxima that rise ≥ `rise` dB above the preceding
    minimum (within 8 ms) and lie ≥ `rise` dB above the linear trend of the window. Returns offsets (ms from t0)."""
    a, b = t0 + lo - 3, t0 + hi + 3
    if a < 8 or b + 2 >= len(db_env):
        return []
    seg = db_env[a:b]
    n = len(seg)
    mx = sum(range(n)) / n
    my = sum(seg) / n
    sxx = sum((i - mx) ** 2 for i in range(n))
    slope = sum((i - mx) * (v - my) for i, v in enumerate(seg)) / sxx
    out = []
    for p in range(t0 + lo, t0 + hi + 1):
        v = db_env[p]
        if v < db_env[p - 1] or v < db_env[p + 1] or v < db_env[p - 2] or v < db_env[p + 2]:
            continue
        if v - min(db_env[p - 8:p]) < rise:
            continue
        if v - (my + slope * (p - a - mx)) < rise:
            continue
        out.append(p - t0)
    return out


def _pct(v, q):
    if not v:
        return float('nan')
    s = sorted(v)
    k = (len(s) - 1) * q
    i = int(k)
    return s[i] + (s[min(i + 1, len(s) - 1)] - s[i]) * (k - i)


def _ripple(env, a, b):
    """std of env/trend − 1, trend = 51 ms moving average; edges of 25 ms excluded."""
    if a - 25 < 0 or b + 25 > len(env) or b - a < 40:
        return None
    pre = [0.0]
    for v in env[a - 25:b + 25]:
        pre.append(pre[-1] + v)
    r = []
    for i in range(a, b):
        j = i - (a - 25)
        tr = (pre[j + 26] - pre[j - 25]) / 51
        if tr > 1e-7:
            r.append(env[i] / tr - 1)
    if len(r) < 30:
        return None
    m = sum(r) / len(r)
    return math.sqrt(sum((v - m) ** 2 for v in r) / len(r))


def di_compare(fi, fr, fc):
    """All TransposeDI metrics for one (input, reference, candidate) triple. Times in ms."""
    nms = min(len(fi['hf_db']), len(fr['hf_db']), len(fc['hf_db']))
    # pick attacks have energy above 1 kHz; synthetic low sine bursts (S5) do not -> broadband envelope
    key = 'hf_db' if len(di_onsets(fi['hf_db'][:nms])) >= 3 else 'bb_db'
    ons = di_onsets(fi[key][:nms])
    det = []
    for o in ons:
        dr, cr = attack_delay(fi[key], fr[key], o)
        dc, cc = attack_delay(fi[key], fc[key], o)
        det.append({'t': o, 'ref': dr, 'cand': dc, 'corr_ref': cr, 'corr_cand': cc,
                    'front_ref': attack_front(fi[key], fr[key], o), 'front_cand': attack_front(fi[key], fc[key], o)})
    rd = [d['ref'] for d in det if d['ref'] is not None]
    cd = [d['cand'] for d in det if d['cand'] is not None]
    lag_r = round(statistics.median(rd)) if rd else 0
    lag_c = round(statistics.median(cd)) if cd else 0
    # double attacks: candidate peaks absent (±3 ms) in the reference and the input
    extra_c = extra_r = 0
    for d in det:
        o = d['t']
        ti = reattacks(fi[key], o)
        tr = reattacks(fr[key], o + round(d['ref'] if d['ref'] is not None else lag_r))
        tc = reattacks(fc[key], o + round(d['cand'] if d['cand'] is not None else lag_c))
        ex = [p for p in tc if all(abs(p - q) > 3 for q in tr + ti)]
        d['extra_cand'] = len(ex)
        d['extra_cand_at'] = ex
        d['extra_ref'] = len([p for p in tr if all(abs(p - q) > 3 for q in ti)])
        # dropout right after the attack: hole ≥12 dB in [o−2, o+45] ms, ≥6 dB deeper than in the reference, absent in the input
        d['dip_in'], d['dip_ref'], d['dip_cand'] = dip_depth(fi[key], o, o + 40), dip_depth(fr[key], o - 2, o + 45), dip_depth(fc[key], o - 2, o + 45)
        d['dropout'] = d['dip_cand'] >= DI_DIP_DB and d['dip_cand'] - d['dip_ref'] >= 6 and d['dip_in'] < DI_DIP_DB
        d['dropout_ref'] = d['dip_ref'] >= DI_DIP_DB and d['dip_in'] < DI_DIP_DB
        extra_c += d['extra_cand']
        extra_r += d['extra_ref']
    minutes = nms / 60000
    # level, 1-s windows, candidate shifted by (lag_c − lag_r)
    sh = lag_c - lag_r
    lev = []
    for k in range(nms // 1000):
        a = k * 1000
        if a + sh < 0 or a + sh + 1000 > len(fc['pow_ms']):
            continue
        pr = sum(fr['pow_ms'][a:a + 1000]) / 1000
        pc = sum(fc['pow_ms'][a + sh:a + sh + 1000]) / 1000
        if 10 * math.log10(max(pr, 1e-20)) > -65:
            lev.append((k, 10 * math.log10(max(pc, 1e-20) / pr)))
    # warble: sustained segments, ≥200 ms between onsets, [o+50, next−10] (≤2 s), ref above −50 dBFS
    wr = []
    bounds = ons + [nms - 60]
    for o, nxt in zip(ons, bounds[1:]):
        if nxt - o < 200:
            continue
        a, b = o + 50, min(nxt - 10, o + 2050)
        if sum(fr['pow_ms'][a + lag_r:b + lag_r]) / max(1, b - a) < 1e-5:
            continue
        ri = _ripple(fi['env5'], a, b)
        rr = _ripple(fr['env5'], a + lag_r, b + lag_r)
        rc = _ripple(fc['env5'], a + lag_c, b + lag_c)
        if rr and rc:
            wr.append({'t': o, 'len': b - a, 'inp': ri, 'ref': rr, 'cand': rc, 'ratio_db': 20 * math.log10(rc / rr)})
    # spectrum
    bd = [(f, c - r) for f, r, c in zip(DI_BANDS, fr['bands'], fc['bands']) if r > max(fr['bands']) - 60]
    bdiff = [v for _, v in bd]
    mean_b = sum(bdiff) / len(bdiff) if bdiff else float('nan')
    diffs = [d['cand'] - d['ref'] for d in det if d['cand'] is not None and d['ref'] is not None]
    med = lambda v: statistics.median(v) if v else float('nan')  # noqa: E731
    fronts = [(d['front_ref'], d['front_cand']) for d in det if d['front_ref'] is not None and d['front_cand'] is not None]
    return {
        'env': key, 'front_diff_med': med([c - r for r, c in fronts]), 'front_ref_med': med([r for r, _ in fronts]),
        'front_cand_med': med([c for _, c in fronts]), 'front_diffs': [c - r for r, c in fronts],
        'n_onsets': len(ons), 'n_valid': len(diffs), 'minutes': minutes, 'lag_ref': lag_r, 'lag_cand': lag_c,
        'delay_ref_med': med(rd), 'delay_ref_p90': _pct(rd, .9), 'delay_cand_med': med(cd), 'delay_cand_p90': _pct(cd, .9),
        'delay_diff_med': med(diffs), 'delay_diff_p90': _pct(diffs, .9), 'diffs': diffs,
        'double_ref_pm': extra_r / minutes if minutes else float('nan'), 'double_cand_pm': extra_c / minutes if minutes else float('nan'),
        'extra_ref': extra_r, 'extra_cand': extra_c,
        'dropouts': sum(d['dropout'] for d in det), 'dropouts_ref': sum(d['dropout_ref'] for d in det),
        'dropout_ref_pm': sum(d['dropout_ref'] for d in det) / minutes if minutes else float('nan'),
        'dropout_cand_pm': sum(d['dropout'] for d in det) / minutes if minutes else float('nan'),
        'level_abs_med': med([abs(v) for _, v in lev]), 'level_abs_p90': _pct([abs(v) for _, v in lev], .9),
        'level_bias': med([v for _, v in lev]), 'level_windows': lev,
        'ripple_inp': med([w['inp'] for w in wr if w['inp']]), 'ripple_ref': med([w['ref'] for w in wr]), 'ripple_cand': med([w['cand'] for w in wr]),
        'warble_med_db': med([w['ratio_db'] for w in wr]), 'warble_p90_db': _pct([w['ratio_db'] for w in wr], .9), 'n_sustain': len(wr),
        'spec_rms_db': math.sqrt(sum(v * v for v in bdiff) / len(bdiff)) if bdiff else float('nan'),
        'spec_shape_rms_db': math.sqrt(sum((v - mean_b) ** 2 for v in bdiff) / len(bdiff)) if bdiff else float('nan'),
        'spec_worst': max(bd, key=lambda z: abs(z[1])) if bd else (0, float('nan')), 'bands': bd,
        'onsets': det, 'sustains': wr,
    }


def di_cases(plan):
    """TransposeDI case rows: V2 plan.csv Transpose on DI (group A) and S5 chords, stage-4 s4_transpose_*,
    V1 dynamic_transpose_* (input ../dynamic.wav, raw/*.flac; baseline nulls against the input at lag 0)."""
    out = [dict(r, ref=str(RUN / 'raw/reference' / f"{r['case']}.wav")) for r in plan
           if r['block'] == 'Transpose' and (r['group'] == 'A' or Path(r['input']).stem == 'S5')]
    st4 = RUN / 'stage4-plan.tsv'
    if st4.exists():
        for r in read_csv(st4, '\t'):
            if r['case'].startswith('s4_transpose_'):
                params = {int(k): float(v) for k, v in (p.split('=', 1) for p in r['params'].split(';') if '=' in p)}
                out.append({'case': r['case'], 'block': 'Transpose', 'input': r['input'], 'group': 'B', 'mode': r['mode'].capitalize(),
                            'params': params, 'ref': str(RUN / 'raw/reference' / f"{r['case']}.wav")})
    for f in sorted((G / 'raw').glob('dynamic_transpose_*.flac')):
        st = int(f.stem.rsplit('_', 1)[1])
        out.append({'case': f'v1_dyn_{st:+03d}', 'block': 'Transpose', 'input': str(G / 'dynamic.wav'), 'group': 'V1', 'mode': 'Mono',
                    'params': {4: (st + 12) / 24}, 'ref': str(f)})
    return out


def di_class(case):
    m = re.search(r'([+-]\d\d)', case.replace('m', '-').replace('p', '+')) if case.startswith('tr_') else re.search(r'([+-]\d\d)', case)
    return m.group(1) if m else '?'


class TransposeDIBlock:
    """Dynamic Transpose metrics on real DI and transient stimuli (attack delay, double attacks, level, warble, spectrum)."""
    name = 'TransposeDI'
    plan_block = 'Transpose'
    default_cases = '.*'
    wants_ctx = True
    cases = staticmethod(di_cases)

    @staticmethod
    def applicable(row):
        return 4 in row['params']

    @staticmethod
    def ref_metrics(case, inp, ours):
        return None

    @staticmethod
    def cand_metrics(path, inp, ours, ctx=None):
        return di_compare(di_features(inp), di_features(ctx['ref']), di_features(path))

    # metric name -> (key ref, key cand, key delta)
    SPEC = [
        ('attack_delay_ms', 'delay_ref_med', 'delay_cand_med', 'delay_diff_med'),
        ('attack_delay_p90_ms', 'delay_ref_p90', 'delay_cand_p90', 'delay_diff_p90'),
        ('attack_front_ms', 'front_ref_med', 'front_cand_med', 'front_diff_med'),
        ('double_attacks_per_min', 'double_ref_pm', 'double_cand_pm', None),
        ('dropouts_per_min', 'dropout_ref_pm', 'dropout_cand_pm', None),
        ('level_abs_delta_median_db', None, 'level_abs_med', 'level_abs_med'),
        ('level_abs_delta_p90_db', None, 'level_abs_p90', 'level_abs_p90'),
        ('level_bias_db', None, 'level_bias', 'level_bias'),
        ('warble_ratio_db', 'ripple_ref', 'ripple_cand', 'warble_med_db'),
        ('warble_ratio_p90_db', None, None, 'warble_p90_db'),
        ('spectral_rms_db', None, 'spec_rms_db', 'spec_rms_db'),
        ('spectral_shape_rms_db', None, 'spec_shape_rms_db', 'spec_shape_rms_db'),
    ]

    @classmethod
    def compare(cls, ref, cand, tol):
        rows = []
        for metric, kr, kc, kd in cls.SPEC:
            t = tol.get((metric, 'point', '', ''))
            r = cand[kr] if kr else None
            c = cand[kc] if kc else None
            d = cand[kd] if kd else (c - r if r is not None and c is not None else None)
            ok = ''
            if t and t['status'] == 'active' and d is not None and not math.isnan(d):
                ok = d <= float(t['limit'])
            rows.append({'point': 'case', 'hz': '', 'metric': metric, 'reference': r, 'candidate': c, 'delta': d,
                         'tolerance': tol_text(t), 'pass': ok})
        rows[0]['detail'] = cand
        return rows

    @staticmethod
    def aggregate(rows, tol):
        det = [r['detail'] for r in rows if 'detail' in r]
        med = lambda v: statistics.median(v) if v else float('nan')  # noqa: E731
        out = []

        def add(metric, ref, cand, delta):
            t = tol.get((metric, 'aggregate', '', ''))
            ok = ''
            if t and t['status'] == 'active' and delta is not None and not math.isnan(delta):
                ok = delta <= float(t['limit'])
            out.append({'point': '*', 'hz': '', 'metric': metric, 'reference': ref, 'candidate': cand, 'delta': delta,
                        'tolerance': tol_text(t), 'pass': ok})
        diffs = [v for d in det for v in d['diffs']]
        rd = [o['ref'] for d in det for o in d['onsets'] if o['ref'] is not None]
        cd = [o['cand'] for d in det for o in d['onsets'] if o['cand'] is not None]
        mins = sum(d['minutes'] for d in det)
        add('attack_delay_ms', med(rd), med(cd), med(diffs))
        add('attack_delay_p90_ms', _pct(rd, .9), _pct(cd, .9), _pct(diffs, .9))
        fr_ = [o['front_ref'] for d in det for o in d['onsets'] if o['front_ref'] is not None and o['front_cand'] is not None]
        fc_ = [o['front_cand'] for d in det for o in d['onsets'] if o['front_ref'] is not None and o['front_cand'] is not None]
        add('attack_front_ms', med(fr_), med(fc_), med([v for d in det for v in d['front_diffs']]))
        add('double_attacks_per_min', sum(d['extra_ref'] for d in det) / mins, sum(d['extra_cand'] for d in det) / mins, None)
        add('dropouts_per_min', sum(d['dropouts_ref'] for d in det) / mins, sum(d['dropouts'] for d in det) / mins, None)
        lv = [abs(v) for d in det for _, v in d['level_windows']]
        add('level_abs_delta_median_db', None, med(lv), med(lv))
        add('level_abs_delta_p90_db', None, _pct(lv, .9), _pct(lv, .9))
        add('level_bias_db', None, med([v for d in det for _, v in d['level_windows']]), None)
        w = [s for d in det for s in d['sustains']]
        add('warble_ratio_db', med([s['ref'] for s in w]), med([s['cand'] for s in w]), med([s['ratio_db'] for s in w]))
        add('warble_ratio_p90_db', None, None, _pct([s['ratio_db'] for s in w], .9))
        add('spectral_rms_db', None, med([d['spec_rms_db'] for d in det]), med([d['spec_rms_db'] for d in det]))
        add('spectral_shape_rms_db', None, med([d['spec_shape_rms_db'] for d in det]), med([d['spec_shape_rms_db'] for d in det]))
        return out

    @staticmethod
    def summary(results):
        """Markdown lines: per-case table + per-interval aggregates."""
        g = {}
        for r in results:
            if r['case'] != '*' and 'detail' in r:
                g[(r['mode'], r['case'])] = r['detail']
        L = ['## Сводка TransposeDI по кейсам', '',
             '| Режим | Кейс | атак | задержка эт./канд., мс (мед.) | Δ мед. / p90, мс | двойные атаки/мин эт./канд. | провалы/мин эт./канд. | \\|ΔL\\| мед./p90, dB | смещение L, dB | пульсация эт./канд., % (Δ dB) | спектр RMS / форма, dB | худшая полоса |',
             '|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|']
        for (mode, case), d in sorted(g.items()):
            L.append(f"| {mode} | {case} | {d['n_valid']}/{d['n_onsets']} | {f2(d['delay_ref_med'])} / {f2(d['delay_cand_med'])} | "
                     f"{f2(d['delay_diff_med'])} / {f2(d['delay_diff_p90'])} | {f2(d['double_ref_pm'])} / {f2(d['double_cand_pm'])} | "
                     f"{f2(d['dropout_ref_pm'])} / {f2(d['dropout_cand_pm'])} | {f2(d['level_abs_med'])} / {f2(d['level_abs_p90'])} | {f2(d['level_bias'])} | "
                     f"{f2(100 * d['ripple_ref'])} / {f2(100 * d['ripple_cand'])} ({f2(d['warble_med_db'])}) | {f2(d['spec_rms_db'])} / {f2(d['spec_shape_rms_db'])} | "
                     f"{d['spec_worst'][0]} Гц {f2(d['spec_worst'][1])} |")
        # per interval class
        L += ['', '## По интервалам', '', '| Режим | Интервал | кейсов | Δзадержки мед. / p90, мс | двойные/мин эт./канд. | провалы/мин эт./канд. | \\|ΔL\\| мед., dB | пульсация Δ мед., dB | спектр RMS мед., dB |',
              '|---|---|---:|---:|---:|---:|---:|---:|---:|']
        cl = {}
        for (mode, case), d in g.items():
            cl.setdefault((mode, di_class(case)), []).append(d)
        med = lambda v: statistics.median(v) if v else float('nan')  # noqa: E731
        for (mode, c), ds in sorted(cl.items()):
            diffs = [v for d in ds for v in d['diffs']]
            mins = sum(d['minutes'] for d in ds)
            L.append(f"| {mode} | {c} | {len(ds)} | {f2(med(diffs))} / {f2(_pct(diffs, .9))} | {f2(sum(d['extra_ref'] for d in ds) / mins)} / {f2(sum(d['extra_cand'] for d in ds) / mins)} | "
                     f"{f2(sum(d['dropouts_ref'] for d in ds) / mins)} / {f2(sum(d['dropouts'] for d in ds) / mins)} | "
                     f"{f2(med([abs(v) for d in ds for _, v in d['level_windows']]))} | {f2(med([s['ratio_db'] for d in ds for s in d['sustains']]))} | {f2(med([d['spec_rms_db'] for d in ds]))} |")
        return L

    @staticmethod
    def extra_outputs(run_dir, results):
        """onsets.csv (per onset) and sustains.csv (per sustained segment) for listening / worst-case lists."""
        with (run_dir / 'onsets.csv').open('w', newline='') as f:
            w = csv.writer(f)
            w.writerow(['case', 'mode', 'onset_s', 'delay_ref_ms', 'delay_cand_ms', 'diff_ms', 'corr_ref', 'corr_cand', 'extra_cand', 'extra_cand_at_ms', 'extra_ref', 'front_ref_ms', 'front_cand_ms', 'dip_in_db', 'dip_ref_db', 'dip_cand_db', 'dropout'])
            for r in results:
                if r['case'] == '*' or 'detail' not in r:
                    continue
                for o in r['detail']['onsets']:
                    diff = o['cand'] - o['ref'] if o['cand'] is not None and o['ref'] is not None else None
                    w.writerow([r['case'], r['mode'], f"{o['t'] / 1000:.3f}", fmt(o['ref']), fmt(o['cand']), fmt(diff),
                                f"{o['corr_ref']:.3f}", f"{o['corr_cand']:.3f}", o['extra_cand'], ' '.join(map(str, o['extra_cand_at'])), o['extra_ref'],
                                fmt(o['front_ref']), fmt(o['front_cand']), f"{o['dip_in']:.1f}", f"{o['dip_ref']:.1f}", f"{o['dip_cand']:.1f}", int(o['dropout'])])
        with (run_dir / 'sustains.csv').open('w', newline='') as f:
            w = csv.writer(f)
            w.writerow(['case', 'mode', 'start_s', 'len_ms', 'ripple_inp_pct', 'ripple_ref_pct', 'ripple_cand_pct', 'ratio_db'])
            for r in results:
                if r['case'] == '*' or 'detail' not in r:
                    continue
                for s in r['detail']['sustains']:
                    w.writerow([r['case'], r['mode'], f"{(s['t'] + 50) / 1000:.3f}", s['len'], f"{100 * (s['inp'] or 0):.2f}",
                                f"{100 * s['ref']:.2f}", f"{100 * s['cand']:.2f}", f"{s['ratio_db']:.2f}"])
        with (run_dir / 'levels.csv').open('w', newline='') as f:
            w = csv.writer(f)
            w.writerow(['case', 'mode', 'window_s', 'delta_db'])
            for r in results:
                if r['case'] != '*' and 'detail' in r:
                    for k, v in r['detail']['level_windows']:
                        w.writerow([r['case'], r['mode'], k, f'{v:.3f}'])


# TransposeTrem (tremolo / fast repeats, 20.12.2026): code in trem_block.py, executed in this module's namespace
# (uses the di_* helpers above; also runs in the worker processes, which re-import this module).
exec(compile((HERE / 'trem_block.py').read_text(encoding='utf-8'), str(HERE / 'trem_block.py'), 'exec'))


# ---------------------------------------------------------------- Doubler + input routing (Mono/Stereo)
DBL_C_SRC = r'''
#include <math.h>
/* sums over [a, b): out = {sL2, sR2, sLR, pkL, pkR, sE2, sLE, sRE} where E = expected dry (eL) */
void stats(const float* L, const float* R, const float* E, long a, long b, double* out) {
    for (int k = 0; k < 8; ++k) out[k] = 0;
    for (long i = a; i < b; ++i) { double l = L[i], r = R[i], e = E[i];
        out[0] += l*l; out[1] += r*r; out[2] += l*r; out[5] += e*e; out[6] += l*e; out[7] += r*e;
        if (fabs(l) > out[3]) out[3] = fabs(l); if (fabs(r) > out[4]) out[4] = fabs(r); }
}
/* xc[k] = sum_{i in [a,b)} L[i] * R[i+k], k = 0..maxlag; e2[k] = sum R[i+k]^2 */
void xcorr(const float* L, const float* R, long n, long a, long b, int maxlag, double* xc, double* e2) {
    for (int k = 0; k <= maxlag; ++k) { double s = 0, q = 0;
        for (long i = a; i < b && i + k < n; ++i) { double r = R[i + k]; s += (double)L[i] * r; q += r * r; }
        xc[k] = s; e2[k] = q; }
}
'''
_DBL_LIB = None


def dbl_lib():
    global _DBL_LIB
    if _DBL_LIB is None:
        import ctypes
        tag = hashlib.sha256(DBL_C_SRC.encode()).hexdigest()[:12]
        d = Path(os.environ.get('REGRESS_SCRATCH') or tempfile.gettempdir())
        d.mkdir(parents=True, exist_ok=True)
        lib = d / f'gojira-dbl-{tag}.dylib'
        if not lib.exists():
            src = d / f'gojira-dbl-{tag}.{os.getpid()}.c'
            src.write_text(DBL_C_SRC)
            tmp = lib.with_suffix(f'.{os.getpid()}.part')
            subprocess.run(['cc', '-O2', '-shared', '-fPIC', '-o', str(tmp), str(src), '-lm'], check=True)
            tmp.rename(lib)
        L = ctypes.CDLL(str(lib))
        fp, dp, l_, i_ = ctypes.POINTER(ctypes.c_float), ctypes.POINTER(ctypes.c_double), ctypes.c_long, ctypes.c_int
        L.stats.argtypes = [fp, fp, fp, l_, l_, dp]
        L.xcorr.argtypes = [fp, fp, l_, l_, l_, i_, dp, dp]
        _DBL_LIB = (L, ctypes)
    return _DBL_LIB


def decode_stereo(path):
    """(L, R) as array('f'); mono files duplicated at unity (as REAPER / to_float_wav)."""
    import array
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', str(path), '-ar', str(SR)] + upmix_filter(path) + ['-f', 'f32le', '-'],
                         capture_output=True, check=True).stdout
    a = array.array('f')
    a.frombytes(raw)
    return a[::2], a[1::2]


DBL_MAXLAG_MS = 40.0
DBL_FLOOR_DB = -150.0


def doubler_metrics(path, inp, ours):
    """Output vs input: dry-L deviation, R level, peaks, zero-lag correlation, R-vs-L lag and correlation at the lag
    (4 segments of 1 s at 20/40/60/80 % of the file), lag spread between segments (LFO detector)."""
    L_, ct = dbl_lib()
    oL, oR = decode_stereo(path)
    iL, iR = decode_stereo(inp)
    mono = not ours.get('stereoIn')
    import array
    eL = array.array('f', ((a + b) * 0.5 for a, b in zip(iL, iR))) if mono else iL   # expected dry L
    n = min(len(oL), len(oR), len(eL))
    fp = ct.POINTER(ct.c_float)
    pL, pR, pE = (ct.cast((ct.c_float * len(x)).from_buffer(x), fp) for x in (oL, oR, eL))
    out = (ct.c_double * 8)()
    a0 = int(0.05 * SR)
    L_.stats(pL, pR, pE, a0, n, out)
    sL2, sR2, sLR, pkL, pkR, sE2 = out[0], out[1], out[2], out[3], out[4], out[5]
    dbf = lambda v: max(DBL_FLOOR_DB, 20 * math.log10(v)) if v > 0 else DBL_FLOOR_DB  # noqa: E731
    rel = lambda s2: (10 * math.log10(s2 / sE2) if s2 > 0 else DBL_FLOOR_DB) if sE2 > 1e-12 else None  # noqa: E731
    m = {'peak_L_db': dbf(pkL), 'peak_R_db': dbf(pkR), 'dry_L_db': rel(sL2), 'wet_rms_db': rel(sR2),
         'corr0': sLR / math.sqrt(sL2 * sR2) if sL2 > 1e-12 and sR2 > 1e-12 else 0.0}
    active = mono and bool(ours.get('doublerOn'))
    m['spread_ms'] = float(ours.get('doublerSpread', 0)) if active else None
    m['synthetic'] = Path(inp).parent == SYN
    if active and n > 5 * SR:
        maxlag = int(DBL_MAXLAG_MS * 1e-3 * SR)
        xc, e2 = (ct.c_double * (maxlag + 1))(), (ct.c_double * (maxlag + 1))()
        tot, tot2, lags = [0.0] * (maxlag + 1), [0.0] * (maxlag + 1), []
        sl2 = (ct.c_double * 8)()
        el2 = 0.0
        for frac in (0.2, 0.4, 0.6, 0.8):
            a = int(n * frac)
            L_.xcorr(pL, pR, n, a, a + SR, maxlag, xc, e2)
            L_.stats(pL, pL, pL, a, a + SR, sl2)
            el2 += sl2[0]
            k = max(range(maxlag + 1), key=lambda j: xc[j] / math.sqrt(e2[j]) if e2[j] > 0 else -1)
            if 0 < k < maxlag and xc[k] > 0:   # parabolic refinement
                y0, y1, y2 = xc[k - 1], xc[k], xc[k + 1]
                den = y0 - 2 * y1 + y2
                lags.append((k + (0.5 * (y0 - y2) / den if den else 0.0)) * 1000.0 / SR)
            else:
                lags.append(k * 1000.0 / SR)
            for j in range(maxlag + 1):
                tot[j] += xc[j]
                tot2[j] += e2[j]
        k = max(range(maxlag + 1), key=lambda j: tot[j] / math.sqrt(tot2[j]) if tot2[j] > 0 else -1)
        m['lag_ms'] = statistics.median(lags)
        m['lag_spread_ms'] = max(lags) - min(lags)
        m['lag_corr'] = tot[k] / math.sqrt(el2 * tot2[k]) if el2 > 0 and tot2[k] > 0 else 0.0
    return m


def doubler_cases(plan):
    return [r for r in plan if r['block'] in ('Doubler', 'routing') and re.match(r'^(doubler_\d|mono_route_|stereo_(baseline|doubler)_)', r['case'])]


class DoublerBlock:
    """Doubler (Mono: L dry, R = (L+R)/2 delayed by Spread) and input routing Mono/Stereo (S1 impulses L/R/L=R/L=−R)."""
    name = 'Doubler'
    default_cases = '.*'
    cases = staticmethod(doubler_cases)

    @staticmethod
    def applicable(row):
        return True

    @staticmethod
    def ref_metrics(case, inp, ours):
        return doubler_metrics(RUN / 'raw/reference' / f'{case}.wav', inp, ours)

    @staticmethod
    def cand_metrics(path, inp, ours):
        return doubler_metrics(path, inp, ours)

    @staticmethod
    def compare(ref, cand, tol):
        rows = []

        def add(metric, r, c, info=False):
            t = tol.get((metric, 'point', '', ''))
            if t is None:
                rows.append({'point': '-', 'metric': metric, 'reference': r, 'candidate': c, 'delta': (c - r) if None not in (r, c) else None,
                             'tolerance': '', 'pass': ''})
                return
            d, ok = check(t['rule'], float(t['limit']) if t['limit'] else 0.0, r, c)
            rows.append({'point': '-', 'metric': metric, 'reference': r, 'candidate': c, 'delta': d,
                         'tolerance': tol_text(t) + (' (info)' if info and t['status'] == 'active' else ''),
                         'pass': ok if t['status'] == 'active' and not info else ''})
        active = cand.get('spread_ms') is not None
        for k in ('peak_L_db', 'peak_R_db', 'dry_L_db', 'wet_rms_db', 'corr0'):
            if ref.get(k) is not None and cand.get(k) is not None:
                # with the doubler on, peaks and zero-lag correlation depend on the (random in the reference) R delay
                add(k, ref[k], cand[k], info=active and k in ('peak_L_db', 'peak_R_db', 'corr0'))
        if active:
            # the reference picks a random R delay per instance (4.9–26 ms) — judge the lag against the Spread setting
            add('lag_ms', cand['spread_ms'], cand.get('lag_ms'))
            add('lag_ref_ms', ref.get('lag_ms'), cand.get('lag_ms'))
            # on real DI the reference R delay is not constant (lag_corr 0.2–0.98) — informational there
            di = not cand.get('synthetic')
            add('lag_spread_ms', ref.get('lag_spread_ms'), cand.get('lag_spread_ms'), info=di)
            add('lag_corr', ref.get('lag_corr'), cand.get('lag_corr'), info=di)
        return rows

    @staticmethod
    def aggregate(rows, tol):
        fails = sum(1 for r in rows if r['pass'] is False)
        judged = sum(1 for r in rows if r['pass'] != '')
        return [{'point': '*', 'metric': 'failed_points', 'reference': 0.0, 'candidate': float(fails), 'delta': float(fails),
                 'tolerance': f'0 из {judged}', 'pass': fails == 0}]

    @staticmethod
    def summary(results):
        L = ['## Кейсы', '', '| Кейс | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |', '|---|---|---:|---:|---:|---|---|']
        for r in results:
            if r['case'] != '*':
                L.append(f"| {r['case']} | {r['metric']} | {f2(r['reference'])} | {f2(r['candidate'])} | {f2(r['delta'])} | {r['tolerance']} | {fmt(r['pass'])} |")
        return L + ['', '`lag_ms`: эталон-колонка = Spread (мс) кейса, эталон сам выбирает случайную задержку 4,9–26 мс (`lag_ref_ms` — для справки). '
                        '`dry_L_db`/`wet_rms_db` — RMS канала относительно ожидаемого сухого сигнала ((L+R)/2 в Mono, L в Stereo). '
                        'Уровни ниже −150 dB считаются тишиной (−150).']


# ---------------------------------------------------------------- Gate
def _db_rms(x, a, b):
    if b <= a:
        return -240.0
    s = 0.0
    for i in range(a, b):
        v = x[i]
        s += v * v
    return 20.0 * math.log10(max(math.sqrt(s / (b - a)), 1e-12))


def _s6_segments():
    out = {}
    for r in read_csv(SYN / 'segments.csv'):
        if r['input'].startswith('S6_') and 'dBFS' in r['description']:
            lvl = int(r['description'].split()[-1].replace('dBFS', ''))
            out.setdefault(r['input'], []).append((int(r['start_sample']), int(r['end_sample']), lvl))
    return out


def _gate_s6_metrics(inp_path, out_path, stem):
    xi = decode_first(inp_path)
    xo = decode_first(out_path)
    segs = _s6_segments()[stem]
    peak_idx = max(range(len(segs)), key=lambda i: segs[i][2])
    up, dn, steps = {}, {}, []
    for idx, (s0, s1, lvl) in enumerate(segs):
        a = s0 + int(0.100 * SR)
        b = min(s1 - int(0.025 * SR), len(xi), len(xo))
        if b <= a:
            continue
        ri = _db_rms(xi, a, b)
        ro = _db_rms(xo, a, b)
        g = ro - ri
        steps.append((idx, lvl, g))
        if idx <= peak_idx:
            up[lvl] = g
        if idx >= peak_idx:
            dn[lvl] = g
    open_lvl = next((l for l in sorted(up) if up[l] >= -3.0), None)
    close_lvl = next((l for l in sorted(dn, reverse=True) if dn[l] < -3.0), None)
    hyst = (open_lvl - close_lvl) if (open_lvl is not None and close_lvl is not None) else None
    common = sorted(set(up) & set(dn))
    dn_up_max = max((abs(dn[l] - up[l]) for l in common if -20.0 <= up[l] <= -0.5), default=0.0)
    return {'kind': 's6', 'up': up, 'dn': dn, 'open_lvl': open_lvl, 'close_lvl': close_lvl,
            'hysteresis_db': hyst, 'dn_up_max': dn_up_max}


def _gate_dyn_metrics(inp_path, out_path):
    xi = decode_first(inp_path)
    xo = decode_first(out_path)
    n = min(len(xi), len(xo))
    bursts = []
    for b in range(6):
        s_on = int((0.5 + b) * SR)
        s_mid = int((0.75 + b) * SR)
        s_end = min(int((0.95 + b) * SR), n)
        ri = _db_rms(xi, s_mid, s_end)
        ro = _db_rms(xo, s_mid, s_end)
        g = ro - ri
        atk = None
        if g >= -30.0:
            for ms in range(0, 150):
                a = s_on + ms * 48
                if a + 96 > n:
                    break
                wi = _db_rms(xi, a, a + 96)
                wo = _db_rms(xo, a, a + 96)
                if wi > -140.0 and (wo - wi) >= g - 3.0:
                    atk = float(ms)
                    break
        bursts.append({'burst': b, 'in_rms_db': ri, 'gain_db': g, 'atk_ms': atk})
    # Release time on decaying chord segments (7.0..10.0 s and 10.0..11.7 s): gain dropping -3 -> -15 dB
    releases = []
    for seg_i, (t0, t1) in enumerate(((7.0, 10.0), (10.0, 11.7))):
        t_m3 = t_m15 = None
        a0, a1 = int(t0 * SR), min(int(t1 * SR), n - 96)
        for a in range(a0, a1, 48):
            wi = _db_rms(xi, a, a + 96)
            wo = _db_rms(xo, a, a + 96)
            if wi < -100.0:
                continue
            gd = wo - wi
            t_ms = a / 48.0
            if t_m3 is None and gd < -3.0:
                t_m3 = t_ms
            if t_m3 is not None and t_m15 is None and gd < -15.0:
                t_m15 = t_ms
                break
        releases.append({'seg': seg_i, 'rel_ms': (t_m15 - t_m3) if (t_m3 is not None and t_m15 is not None) else None})
    return {'kind': 'dyn', 'bursts': bursts, 'releases': releases}


def _gate_di_env(inp_path, out_path):
    xi = decode_first(inp_path)
    xo = decode_first(out_path)
    win = 240  # 5 ms
    n = min(len(xi), len(xo))
    env_i, env_o = [], []
    for a in range(0, n - win + 1, win):
        env_i.append(_db_rms(xi, a, a + win))
        env_o.append(_db_rms(xo, a, a + win))
    return {'kind': 'di', 'env_i': env_i, 'env_o': env_o}


def gate_cases(plan):
    out = [r for r in plan if r['block'] == 'Gate' and 'S6_' in r['input'] and not r['case'].endswith('_repeat')]
    out += [r for r in plan if r['case'] in ('gate_m60_A02', 'gate_m60_A05')]
    for x in ('0', '0.25', '0.5', '0.75', '1'):
        f = G / 'raw' / f'dynamic_gate_{x}.flac'
        if f.exists():
            thr = -96.0 + 96.0 * float(x)
            out.append({'case': f.stem, 'block': 'Gate', 'input': str(G / 'dynamic.wav'), 'group': 'V1',
                        'mode': 'Mono', 'params': {2: 1.0, 3: float(x)}, 'ref': str(f),
                        'ours_override': {'gateThresh': round(thr, 2), 'stereoIn': 0}})
    return out


class GateBlock:
    """NoiseGate regression: V2 S6 steps (curve, open/close, hysteresis), V1 dynamic_gate_* (gain, attack/release), V2 DI A02/A05."""
    name = 'Gate'
    default_cases = '.*'
    wants_ctx = True
    wants_ref_ctx = True
    cases = staticmethod(gate_cases)
    _thr_cache = None

    @classmethod
    def _gate_thresholds(cls):
        if cls._thr_cache is None:
            cls._thr_cache = {r['case']: r for r in read_csv(RUN / 'metrics/gate-thresholds.csv')}
        return cls._thr_cache

    @staticmethod
    def applicable(row):
        return True

    @classmethod
    def ref_metrics(cls, case, inp, ours, ctx=None):
        ref_path = Path(ctx['ref'] or (RUN / 'raw/reference' / f'{case}.wav'))
        if case.startswith('dynamic_gate_'):
            return _gate_dyn_metrics(inp, ref_path)
        if case.startswith('gate_m60_A'):
            return _gate_di_env(inp, ref_path)
        m = _gate_s6_metrics(inp, ref_path, Path(inp).stem)
        thr = cls._gate_thresholds().get(case)
        if thr:
            m['thr_open'] = int(round(float(thr['first_open_input_peak_dbfs'])))
            m['thr_close'] = int(round(float(thr['first_close_input_peak_dbfs'])))
        return m

    @staticmethod
    def cand_metrics(path, inp, ours, ctx=None):
        case = ctx['case']
        if case.startswith('dynamic_gate_'):
            return _gate_dyn_metrics(inp, path)
        if case.startswith('gate_m60_A'):
            return _gate_di_env(inp, path)
        return _gate_s6_metrics(inp, path, Path(inp).stem)

    @staticmethod
    def compare(ref, cand, tol):
        rows = []

        def add(point, metric, r, c, rule_override=None, info=False):
            t = tol.get((metric, 'point', '', ''))
            if t is None:
                return
            lim = float(t['limit']) if t['limit'] else 0.0
            d, ok = check(rule_override or t['rule'], lim, r, c)
            active = t['status'] == 'active' and not info
            rows.append({'point': point, 'metric': metric, 'reference': r, 'candidate': c, 'delta': d,
                         'tolerance': tol_text(t) + (' (info)' if info and t['status'] == 'active' else ''),
                         'pass': ok if active else ''})

        if ref['kind'] == 's6':
            open_steps = [(l, ref['up'][l], cand['up'][l]) for l in sorted(ref['up'])
                          if l in cand['up'] and ref['up'][l] >= -3.0]
            if open_steps:
                worst = max(open_steps, key=lambda x: abs(x[2] - x[1]))
                add(f'open_max@{worst[0]}dB', 'gain_curve_db', worst[1], worst[2])
            trans_steps = [(l, ref['up'][l], cand['up'][l]) for l in sorted(ref['up'])
                           if l in cand['up'] and -25.0 <= ref['up'][l] < -3.0]
            if trans_steps:
                worst_t = max(trans_steps, key=lambda x: abs(x[2] - x[1]))
                add(f'trans_max@{worst_t[0]}dB', 'gain_curve_db', worst_t[1], worst_t[2], info=True)
            add('open', 'open_close_level_dbfs', ref.get('thr_open', ref['open_lvl']), cand['open_lvl'])
            add('close', 'open_close_level_dbfs', ref.get('thr_close', ref['close_lvl']), cand['close_lvl'])
            add('hysteresis', 'hysteresis_db', ref['hysteresis_db'], cand['hysteresis_db'])
        elif ref['kind'] == 'dyn':
            for rb, cb in zip(ref['bursts'], cand['bursts']):
                if rb['gain_db'] >= -3.0:
                    add(f"b{rb['burst']}", 'gain_curve_db', rb['gain_db'], cb['gain_db'])
                if rb['atk_ms'] is not None or cb['atk_ms'] is not None:
                    add(f"atk_b{rb['burst']}", 'attack_release_ms', rb['atk_ms'], cb['atk_ms'])
            for rr, cr in zip(ref['releases'], cand['releases']):
                if rr['rel_ms'] is not None or cr['rel_ms'] is not None:
                    add(f"rel_s{rr['seg']}", 'attack_release_ms', rr['rel_ms'], cr['rel_ms'])
        elif ref['kind'] == 'di':
            open_d, trans_d = [], []
            for ei, er, ec in zip(ref['env_i'], ref['env_o'], cand['env_o']):
                if ei > -45.0 and (er - ei) >= -1.0:
                    open_d.append(ec - er)
                elif -60.0 < ei <= -45.0:
                    trans_d.append(ec - er)
            if open_d:
                med_abs = statistics.median(abs(v) for v in open_d)
                max_abs = max(abs(v) for v in open_d)
                add('open_med_abs', 'gain_curve_db', 0.0, med_abs)
                add('open_max_abs', 'gain_curve_db', 0.0, max_abs, info=True)
            if trans_d:
                add('trans_med', 'di_transition_db', 0.0, statistics.median(trans_d), info=True)
                add('trans_p90_abs', 'di_transition_db', 0.0, _pct([abs(v) for v in trans_d], 0.9), info=True)
        return rows

    @staticmethod
    def aggregate(rows, tol):
        fails = sum(1 for r in rows if r['pass'] is False)
        judged = sum(1 for r in rows if r['pass'] != '')
        return [{'point': '*', 'metric': 'failed_points', 'reference': 0.0, 'candidate': float(fails), 'delta': float(fails),
                 'tolerance': f'0 из {judged}', 'pass': fails == 0}]

    @staticmethod
    def summary(results):
        L = ['## Кейсы Gate', '', '| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |', '|---|---|---|---:|---:|---:|---|---|']
        for r in results:
            if r['case'] != '*':
                L.append(f"| {r['case']} | {r['point']} | {r['metric']} | {f2(r['reference'])} | {f2(r['candidate'])} | {f2(r['delta'])} | {r['tolerance']} | {fmt(r['pass'])} |")
        return L + ['', 'Примечание: в `gate-curve.csv` эталон имеет симметричную кривую экспандера (`dn − up = 0.00 dB`), '
                        'а `1 dB` разница `open − close` в `gate-thresholds.csv` определяется шагом ступеней S6 (1 dB).']


# ---------------------------------------------------------------- EQ
EQ_BAND_HZ = {109: 65.0, 110: 125.0, 111: 250.0, 112: 500.0, 113: 1000.0, 114: 2000.0, 115: 4000.0, 116: 8000.0, 117: 16000.0}
EQ_NFFT = 32768
EQ_START = 48000 - 2400


def _eq_ref_table():
    tbl = {}
    for r in read_csv(RUN / 'metrics/eq.csv'):
        if r['channel'] == 'L':
            tbl.setdefault(r['case'], []).append((float(r['hz']), float(r['gain_db'])))
    for k in tbl:
        tbl[k].sort()
    return tbl


def _eq_fc_slope(pts, is_hpf):
    """-3 dB crossing frequency (Hz, log-interpolated) and stopband slope (dB/oct)."""
    fc = None
    seq = list(reversed(pts)) if is_hpf else pts
    for (f1, g1), (f2, g2) in zip(seq, seq[1:]):
        if g1 >= -3.0 >= g2 and g1 != g2:
            t = (-3.0 - g1) / (g2 - g1)
            fc = f1 * ((f2 / f1) ** t)
            break
    slope = None
    if fc is not None:
        target = fc / 2.0 if is_hpf else fc * 2.0
        if 20.0 <= target <= 20000.0:
            near_fc = min(pts, key=lambda x: abs(math.log2(x[0] / fc)))
            near_t = min(pts, key=lambda x: abs(math.log2(x[0] / target)))
            if near_t[0] != near_fc[0]:
                octs = math.log2(near_t[0] / near_fc[0])
                slope = (near_t[1] - near_fc[1]) / abs(octs)
    return fc, slope


def eq_cases(plan):
    return [r for r in plan if r['block'] == 'EQ' and not r['case'].endswith('_repeat') and Path(r['input']).stem == 'S1']


class EQBlock:
    """GraphicEQ9 vs metrics/eq.csv (36 band cases ±6/±12 dB + eq_flat + HPF eq_118_* + LPF eq_119_*)."""
    name = 'EQ'
    default_cases = r'^(eq_flat|eq_1(?:09|1[0-7])_[+-](?:06|12)|eq_11[89]_[\d.]+)$'
    wants_ctx = True
    wants_ref_ctx = True
    cases = staticmethod(eq_cases)
    _ref_tbl = None
    _s1_fft = None

    @classmethod
    def _get_ref_tbl(cls):
        if cls._ref_tbl is None:
            cls._ref_tbl = _eq_ref_table()
        return cls._ref_tbl

    @classmethod
    def _get_s1_fft(cls, inp):
        if cls._s1_fft is None:
            x = decode_first(inp)
            cls._s1_fft = A.fft(list(x[EQ_START:EQ_START + EQ_NFFT]))
        return cls._s1_fft

    @staticmethod
    def applicable(row):
        return True

    @classmethod
    def ref_metrics(cls, case, inp, ours, ctx=None):
        pts = cls._get_ref_tbl().get(case, [])
        return {'case': case, 'pts': pts}

    @classmethod
    def cand_metrics(cls, path, inp, ours, ctx=None):
        case = ctx['case']
        ref_pts = cls._get_ref_tbl().get(case, [])
        hzs = [h for h, _ in ref_pts]
        base_z = cls._get_s1_fft(inp)
        x = decode_first(path)
        z = A.fft(list(x[EQ_START:EQ_START + EQ_NFFT]))
        pts = []
        for hz in hzs:
            k = round(hz * EQ_NFFT / SR)
            if 0 < k < EQ_NFFT // 2 and abs(base_z[k]) > 1e-12:
                pts.append((hz, 20.0 * math.log10(max(abs(z[k] / base_z[k]), 1e-12))))
        return {'case': case, 'pts': pts}

    @staticmethod
    def compare(ref, cand, tol):
        case = ref['case']
        r_map = dict(ref['pts'])
        c_map = dict(cand['pts'])
        is_filt = case.startswith(('eq_118_', 'eq_119_'))
        errs_in, errs_all = [], []
        for hz, rv in r_map.items():
            if hz not in c_map:
                continue
            d = c_map[hz] - rv
            errs_all.append(d)
            if 65.0 <= hz <= 8000.0 and (not is_filt or rv > -30.0):
                errs_in.append(d)
        rms_in = math.sqrt(sum(e * e for e in errs_in) / len(errs_in)) if errs_in else float('nan')
        rms_all = math.sqrt(sum(e * e for e in errs_all) / len(errs_all)) if errs_all else float('nan')
        rows = []
        t_in = tol[('curve_rms_error_db', 'point', '65', '8000')]
        rows.append({'point': '65-8k', 'metric': 'curve_rms_error_db', 'reference': 0.0, 'candidate': rms_in, 'delta': rms_in,
                     'tolerance': tol_text(t_in), 'pass': (rms_in <= float(t_in['limit'])) if not math.isnan(rms_in) else False})
        t_all = tol[('curve_rms_full_db', 'point', '20', '20000')]
        rows.append({'point': 'full', 'metric': 'curve_rms_full_db', 'reference': 0.0, 'candidate': rms_all, 'delta': rms_all,
                     'tolerance': tol_text(t_all), 'pass': ''})
        m = re.match(r'^eq_(\d{3})_', case)
        if m:
            idx = int(m.group(1))
            if idx in EQ_BAND_HZ:
                fc = EQ_BAND_HZ[idx]
                hz_n = min(r_map, key=lambda h: abs(math.log2(h / fc)))
                t_pk = tol[('band_peak_gain_db', 'point', '', '')]
                d, ok = check(t_pk['rule'], float(t_pk['limit']), r_map[hz_n], c_map.get(hz_n))
                rows.append({'point': f'{fc:g}Hz', 'metric': 'band_peak_gain_db', 'reference': r_map[hz_n], 'candidate': c_map.get(hz_n),
                             'delta': d, 'tolerance': tol_text(t_pk), 'pass': ok})
            elif idx in (118, 119):
                is_hpf = (idx == 118)
                fc_r, sl_r = _eq_fc_slope(ref['pts'], is_hpf)
                fc_c, sl_c = _eq_fc_slope(cand['pts'], is_hpf)
                t_fc = tol[('filter_fc_pct', 'point', '', '')]
                d, ok = check(t_fc['rule'], float(t_fc['limit']), fc_r, fc_c)
                rows.append({'point': 'fc', 'metric': 'filter_fc_pct', 'reference': fc_r, 'candidate': fc_c,
                             'delta': d, 'tolerance': tol_text(t_fc), 'pass': ok})
                t_sl = tol[('filter_slope_db_oct', 'point', '', '')]
                rows.append({'point': 'slope', 'metric': 'filter_slope_db_oct', 'reference': sl_r, 'candidate': sl_c,
                             'delta': (sl_c - sl_r) if None not in (sl_r, sl_c) else None,
                             'tolerance': tol_text(t_sl), 'pass': ''})
        return rows

    @staticmethod
    def aggregate(rows, tol):
        vals = [r['candidate'] for r in rows if r['metric'] == 'curve_rms_error_db' and r['candidate'] is not None and not math.isnan(r['candidate'])]
        mx = max(vals) if vals else float('nan')
        t_agg = tol[('curve_rms_error_db', 'aggregate', '65', '8000')]
        fails = sum(1 for r in rows if r['pass'] is False)
        judged = sum(1 for r in rows if r['pass'] != '')
        return [
            {'point': '*', 'metric': 'curve_rms_error_db', 'reference': 0.0, 'candidate': mx, 'delta': mx,
             'tolerance': tol_text(t_agg), 'pass': (mx <= float(t_agg['limit'])) if not math.isnan(mx) else False},
            {'point': '*', 'metric': 'failed_points', 'reference': 0.0, 'candidate': float(fails), 'delta': float(fails),
             'tolerance': f'0 из {judged}', 'pass': fails == 0},
        ]

    @staticmethod
    def summary(results):
        L = ['## Кейсы EQ', '', '| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |', '|---|---|---|---:|---:|---:|---|---|']
        for r in results:
            if r['case'] != '*' and r['metric'] in ('curve_rms_error_db', 'band_peak_gain_db', 'filter_fc_pct', 'filter_slope_db_oct'):
                L.append(f"| {r['case']} | {r['point']} | {r['metric']} | {f2(r['reference'])} | {f2(r['candidate'])} | {f2(r['delta'])} | {r['tolerance']} | {fmt(r['pass'])} |")
        return L


# ---------------------------------------------------------------- Delay (reuses check_delay.py)
def _parse_set_list(sets):
    out = {}
    for kv in sets:
        k, v = kv.split('=', 1)
        try:
            out[k] = float(v)
        except ValueError:
            out[k] = v
    return out


def delay_cases(plan):
    out = []
    for c in CD.load_cases():
        sets, T, bpm, pp, notes = CD.our_settings(c)
        ours = _parse_set_list(sets)
        ours['_bpm'] = bpm
        ours['_tail_sec'] = 12.0 if c['case'].startswith('tail_') else max(0.0, CD.wav_seconds(c['ref']) - CD.wav_seconds(c['input']))
        out.append({'case': c['case'], 'block': 'Delay', 'input': c['input'], 'group': 'DLY',
                    'mode': c['mode'], 'params': {}, 'ref': c['ref'], 'ours_override': ours,
                    'delay_meta': {'T': T, 'bpm': bpm, 'pp': pp, 'notes': notes, 'case': c['case']}})
    # Stability cases: Feedback 100% (60 s DI + impulse)
    plan_map = {r['case']: r for r in plan}
    di = Path(plan_map['delay_400_A01']['input']) if 'delay_400_A01' in plan_map else None
    stab_jobs = []
    if di and di.exists():
        for pp in (0, 1):
            for drive in (0, 4, 10):
                stab_jobs.append((f'stab_di_pp{pp}_drive{drive}', str(di), 60.0, pp, drive))
    stab_jobs.append(('stab_imp_pp1', str(SYN / 'S8.wav'), 0.0, 1, 0))
    stab_jobs.append(('stab_imp_pp0', str(SYN / 'S8.wav'), 0.0, 0, 0))
    for name, inp, tail, pp, drive in stab_jobs:
        ours = {'postFxSecOn': 1, 'dlyOn': 1, 'dlyFb': 100, 'dlyMix': 50, 'dlyTone': 5,
                'dlyDrive': drive, 'dlyPingPong': pp, 'dlySync': 'Free', 'dlyTime': 400,
                'inputGain': 0.0, '_tail_sec': tail}
        out.append({'case': name, 'block': 'Delay', 'input': inp, 'group': 'STAB', 'mode': 'Mono',
                    'params': {}, 'ref': None, 'ours_override': ours, 'delay_meta': {'stab': True, 'pp': bool(pp), 'drive': drive}})
    return out


class DelayBlock:
    """TapeDelayPedal regression powered by check_delay.py (first repeat, repeat levels, anti-phase silence, FB=100% stability)."""
    name = 'Delay'
    default_cases = '.*'
    wants_ctx = True
    wants_ref_ctx = True
    cases = staticmethod(delay_cases)

    @staticmethod
    def applicable(row):
        return True

    @staticmethod
    def ref_metrics(case, inp, ours, ctx=None):
        meta = ctx['row']['delay_meta']
        if meta.get('stab'):
            return {'stab': True}
        ref_path = ctx['ref']
        scratch = os.environ.get('REGRESS_SCRATCH') or tempfile.gettempdir()
        rw = CD.ref_wav({'case': case, 'ref': ref_path}, scratch)
        T, pp = meta['T'], meta['pp']
        sec = 0.5 + (2 * CD.N_REP + 2) * T / 1000.0 + 1.5
        sr, inp_ch = CD.read_wav(inp, max_sec=3.0)
        onset = max(range(len(inp_ch[0])), key=lambda i: abs(inp_ch[0][i]))
        _, rr = CD.read_wav(rw, max_sec=onset / sr + sec)
        pk = max(max(abs(v) for v in x) for x in rr)
        return {'stab': False, 'case': case, 'meta': meta, 'onset': onset, 'sr': sr, 'sec': sec,
                'repeats': CD.repeats(rr, sr, onset, T, pp), 'peak_db': 20.0 * math.log10(pk + 1e-30)}

    @staticmethod
    def cand_metrics(path, inp, ours, ctx=None):
        meta = ctx['row']['delay_meta']
        if meta.get('stab'):
            sr, ch = CD.read_wav(str(path))
            n = len(ch[0])
            sec_rms = [CD.db(sum(v * v for x in ch[:2] for v in x[s * sr:(s + 1) * sr]) / (2 * sr))
                       for s in range(0, n // sr)]
            pk = max(max(abs(v) for v in x) for x in ch[:2])
            over = sum(1 for x in ch[:2] for v in x if abs(v) >= 1.0)
            r_first = max(sec_rms[:10]) if sec_rms else -300.0
            r_last = max(sec_rms[-10:]) if sec_rms else -300.0
            return {'stab': True, 'case': ctx['case'], 'peak_dbfs': 20.0 * math.log10(pk + 1e-30),
                    'over': over, 'rms_first10': r_first, 'rms_last10': r_last, 'growth_db': r_last - r_first}
        T, pp = meta['T'], meta['pp']
        sec = 0.5 + (2 * CD.N_REP + 2) * T / 1000.0 + 1.5
        sr, inp_ch = CD.read_wav(inp, max_sec=3.0)
        onset = max(range(len(inp_ch[0])), key=lambda i: abs(inp_ch[0][i]))
        _, cc = CD.read_wav(str(path), max_sec=onset / sr + sec)
        pk = max(max(abs(v) for v in x) for x in cc)
        return {'stab': False, 'case': ctx['case'], 'repeats': CD.repeats(cc, sr, onset, T, pp),
                'peak_db': 20.0 * math.log10(pk + 1e-30)}

    @staticmethod
    def compare(ref, cand, tol):
        rows = []
        if ref.get('stab'):
            t_pk = tol[('stability_peak_dbfs', 'point', '', '')]
            t_gr = tol[('stability_growth_db', 'point', '', '')]
            ok_pk = (cand['peak_dbfs'] <= float(t_pk['limit'])) and (cand['over'] == 0)
            ok_gr = cand['growth_db'] <= float(t_gr['limit'])
            rows.append({'point': 'peak', 'metric': 'stability_peak_dbfs', 'reference': 0.0, 'candidate': cand['peak_dbfs'],
                         'delta': cand['peak_dbfs'], 'tolerance': tol_text(t_pk), 'pass': ok_pk})
            rows.append({'point': 'growth', 'metric': 'stability_growth_db', 'reference': cand['rms_first10'], 'candidate': cand['rms_last10'],
                         'delta': cand['growth_db'], 'tolerance': tol_text(t_gr), 'pass': ok_gr})
            return rows
        case = ref['case']
        comp = CD.level_comparable(ref['meta'])
        t_fr = tol[('first_repeat_ms', 'point', '', '')]
        t_lv = tol[('repeat_level_db', 'point', '', '')]
        for (ci, k, _exp, tr, er), (_, _, _, tc, ec) in zip(ref['repeats'], cand['repeats']):
            chn = 'LR'[ci]
            if k == 1 and er > -150:
                d, ok = check(t_fr['rule'], float(t_fr['limit']), tr, tc)
                rows.append({'point': f'{chn} k=1', 'metric': 'first_repeat_ms', 'reference': tr, 'candidate': tc,
                             'delta': d, 'tolerance': tol_text(t_fr), 'pass': ok})
            if er > -100:
                d, ok = check(t_lv['rule'], float(t_lv['limit']), er, ec)
                rows.append({'point': f'{chn} k={k}', 'metric': 'repeat_level_db', 'reference': er, 'candidate': ec,
                             'delta': d, 'tolerance': tol_text(t_lv) + ('' if comp else ' (info)'),
                             'pass': ok if comp else ''})
        if case == 'stereo_delay_anti':
            t_si = tol[('silence_db', 'point', '', '')]
            rows.append({'point': 'LR', 'metric': 'silence_db', 'reference': ref['peak_db'], 'candidate': cand['peak_db'],
                         'delta': cand['peak_db'] - ref['peak_db'], 'tolerance': tol_text(t_si),
                         'pass': cand['peak_db'] <= float(t_si['limit'])})
        return rows

    @staticmethod
    def aggregate(rows, tol):
        fails = sum(1 for r in rows if r['pass'] is False)
        judged = sum(1 for r in rows if r['pass'] != '')
        return [{'point': '*', 'metric': 'failed_points', 'reference': 0.0, 'candidate': float(fails), 'delta': float(fails),
                 'tolerance': f'0 из {judged}', 'pass': fails == 0}]

    @staticmethod
    def summary(results):
        fr = [abs(r['delta']) for r in results if r['metric'] == 'first_repeat_ms' and r['delta'] is not None]
        lv = [abs(r['delta']) for r in results if r['metric'] == 'repeat_level_db' and r['pass'] != '' and r['delta'] is not None]
        li = [abs(r['delta']) for r in results if r['metric'] == 'repeat_level_db' and r['pass'] == '' and r['delta'] is not None]
        med = lambda v: statistics.median(v) if v else float('nan')  # noqa: E731
        L = ['## Сводка Delay', '',
             f"- `first_repeat_ms`: |Δ| max = {f2(max(fr) if fr else float('nan'))} мс (n={len(fr)})",
             f"- `repeat_level_db` (active): |Δ| median = {f2(med(lv))} dB, max = {f2(max(lv) if lv else float('nan'))} dB (n={len(lv)})",
             f"- `repeat_level_db` (info): |Δ| median = {f2(med(li))} dB, max = {f2(max(li) if li else float('nan'))} dB (n={len(li)})",
             '', '## Стабильность Feedback 100 %', '',
             '| Кейс | Метрика | Эталон / Нач. | Кандидат / Кон. | Δ | Допуск | Итог |', '|---|---|---:|---:|---:|---|---|']
        for r in results:
            if r['case'].startswith('stab_') or r['case'] == 'stereo_delay_anti':
                L.append(f"| {r['case']} | {r['metric']} | {f2(r['reference'])} | {f2(r['candidate'])} | {f2(r['delta'])} | {r['tolerance']} | {fmt(r['pass'])} |")
        return L


# ---------------------------------------------------------------- Reverb
REV_C_SRC = r'''
#include <math.h>
static void biquad_run(const float* in, float* out, int n, double b0, double b1, double b2, double a1, double a2) {
    double z1 = 0, z2 = 0;
    for (int i = 0; i < n; ++i) {
        double x = in[i], y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        out[i] = (float)y;
    }
}
/* 4th-order Butterworth octave bandpass: 2nd-order HPF @ fc/sqrt(2) + 2nd-order LPF @ fc*sqrt(2) */
void octave_bpf(const float* in, float* out, float* tmp, int n, double sr, double fc) {
    const double q = 0.7071067811865475;
    double fh = fc / 1.4142135623730951;
    double fl = fc * 1.4142135623730951;
    if (fl > sr * 0.48) fl = sr * 0.48;
    double w = 2.0 * M_PI * fh / sr, cw = cos(w), sw = sin(w), al = sw / (2.0 * q), a0 = 1.0 + al;
    biquad_run(in, tmp, n, (1.0 + cw) * 0.5 / a0, -(1.0 + cw) / a0, (1.0 + cw) * 0.5 / a0, -2.0 * cw / a0, (1.0 - al) / a0);
    w = 2.0 * M_PI * fl / sr; cw = cos(w); sw = sin(w); al = sw / (2.0 * q); a0 = 1.0 + al;
    biquad_run(tmp, out, n, (1.0 - cw) * 0.5 / a0, (1.0 - cw) / a0, (1.0 - cw) * 0.5 / a0, -2.0 * cw / a0, (1.0 - al) / a0);
}
'''
_REV_LIB = None
REV_OCTAVES = [125, 250, 500, 1000, 2000, 4000, 8000]
REV_PREDELAY_TARGET_MS = 51.02


def rev_lib():
    global _REV_LIB
    if _REV_LIB is None:
        import ctypes
        tag = hashlib.sha256(REV_C_SRC.encode()).hexdigest()[:12]
        d = Path(os.environ.get('REGRESS_SCRATCH') or tempfile.gettempdir())
        d.mkdir(parents=True, exist_ok=True)
        lib = d / f'gojira-rev-{tag}.dylib'
        if not lib.exists():
            src = d / f'gojira-rev-{tag}.{os.getpid()}.c'
            src.write_text(REV_C_SRC)
            tmp = lib.with_suffix(f'.{os.getpid()}.part')
            subprocess.run(['cc', '-O2', '-shared', '-fPIC', '-o', str(tmp), str(src), '-lm'], check=True)
            tmp.rename(lib)
        L = ctypes.CDLL(str(lib))
        fp = ctypes.POINTER(ctypes.c_float)
        L.octave_bpf.argtypes = [fp, fp, fp, ctypes.c_int, ctypes.c_double, ctypes.c_double]
        _REV_LIB = (L, ctypes)
    return _REV_LIB


def _write_impulse_wav(path: Path, sr: int, sec: float = 2.0, onset_s: float = 0.5, amp: float = 0.5011872):
    if path.exists():
        return path
    path.parent.mkdir(parents=True, exist_ok=True)
    n = int(round(sr * sec))
    onset = int(round(sr * onset_s))
    buf = bytearray(n * 8)
    struct.pack_into('<ff', buf, onset * 8, amp, amp)
    with path.open('wb') as f:
        f.write(struct.pack('<4sI4s4sIHHIIHH4sI', b'RIFF', 36 + len(buf), b'WAVE', b'fmt ', 16, 3, 2, sr, sr * 8, 8, 32, b'data', len(buf)))
        f.write(buf)
    return path


def _rt60_t20(x, sr, onset_idx):
    win = int(round(sr * 0.1))
    energy = [sum(float(v) * float(v) for v in x[k:k + win]) for k in range(onset_idx, len(x) - win + 1, win)]
    total = sum(energy)
    if total <= 1e-30:
        return float('nan')
    rem, pts = total, []
    for j, e in enumerate(energy):
        lv = 10.0 * math.log10(max(rem / total, 1e-30))
        if -25.0 <= lv <= -5.0:
            pts.append((j * 0.1, lv))
        rem = max(0.0, rem - e)
    if len(pts) < 3:
        return float('nan')
    tx = statistics.mean(t for t, _ in pts)
    vy = statistics.mean(v for _, v in pts)
    den = sum((t - tx) ** 2 for t, _ in pts)
    slope = sum((t - tx) * (v - vy) for t, v in pts) / max(den, 1e-20)
    return -60.0 / slope if slope < 0 else float('nan')


def _rev_tail_metrics(path, sr=SR, onset_s=1.0):
    import array
    L_, ct = rev_lib()
    x = decode_first(path) if sr == SR else array.array('f', CD.read_wav(str(path))[1][0])
    onset = int(round(onset_s * sr))
    bb_rt = _rt60_t20(x, sr, onset)
    n = len(x)
    x_buf = (ct.c_float * n).from_buffer(x)
    out_buf = (ct.c_float * n)()
    tmp_buf = (ct.c_float * n)()
    oct_rt = {}
    for fc in REV_OCTAVES:
        L_.octave_bpf(x_buf, out_buf, tmp_buf, n, float(sr), float(fc))
        oct_rt[fc] = _rt60_t20(out_buf, sr, onset)
    # 100 ms windows from onset
    win = int(round(0.1 * sr))
    win_e = [sum(float(v) * float(v) for v in x[k:k + win]) / win for k in range(onset, n - win + 1, win)]
    # HF ratio for darkMode check over [onset+0.1s, onset+4.0s]
    s0 = onset + int(0.1 * sr)
    s1 = min(n, onset + int(4.0 * sr))
    bb_e = sum(float(x[i]) * float(x[i]) for i in range(s0, s1))
    hf_e = sum((float(x[i]) - float(x[i - 1])) ** 2 for i in range(s0 + 1, s1))
    hf_ratio_db = 10.0 * math.log10(max(hf_e, 1e-30) / max(bb_e, 1e-30))
    # Brickwall FFT-bin RT60 around 8 kHz (7600..8400 Hz, 1.1 s vs 2.1 s) avoids BPF skirt leakage under darkMode LPF
    nfft = 16384
    w8 = [0.5 - 0.5 * math.cos(2.0 * math.pi * i / (nfft - 1)) for i in range(nfft)]
    k0, k1 = int(7600.0 * nfft / sr), int(8400.0 * nfft / sr)
    def _bin_db(t_s):
        a = int(round(t_s * sr))
        if a + nfft > n:
            return float('nan')
        z = A.fft([float(x[a + i]) * w8[i] for i in range(nfft)])
        return 10.0 * math.log10(max(sum(abs(z[k]) ** 2 for k in range(k0, k1 + 1)), 1e-30))
    e1, e2 = _bin_db(onset_s + 0.1), _bin_db(onset_s + 1.1)
    rt60_8k_fft = (-60.0 / (e2 - e1)) if (not math.isnan(e1) and not math.isnan(e2) and e2 < e1) else float('nan')
    return {'kind': 'tail', 'rt60_bb': bb_rt, 'rt60_oct': oct_rt, 'rt60_8k_fft': rt60_8k_fft,
            'win_e': win_e, 'hf_ratio_db': hf_ratio_db}


REV_MIX_FULL = 'reverb_0_0.5'  # 100 %, S8 input with decay 50 %
REV_MIX_EXTRA = {f'reverb_133_{k / 100:g}': k for k in (80, 85, 90, 95)}
REV_MIX_KNOB = {f'reverb_133_{k / 100:g}': k for k in (0, 25, 50, 75)}
REV_MIX_KNOB.update(REV_MIX_EXTRA)
REV_MIX_CASES = tuple(REV_MIX_KNOB)
REV_MIX_KNOB[REV_MIX_FULL] = 100


def _rev_mix_metrics(path, inp):
    """Mix law on S8 (impulse at 1.0 s): dry gain = output/input energy in [0.99; 1.04) s (before the 51 ms predelay),
    wet energy (L+R) in [1.1; 3.0) s. Floors: −100 dB."""
    def e(x, a, b):
        return sum(float(v) * float(v) for v in x[int(a * SR):min(len(x), int(b * SR))])
    l, r = decode_stereo(path)
    xi = decode_first(inp)
    dry_db = max(-100.0, 10.0 * math.log10(max(e(l, 0.99, 1.04), 1e-30) / max(e(xi, 0.99, 1.04), 1e-30)))
    return {'mix_dry_db': dry_db, 'mix_wet_e': e(l, 1.1, 3.0) + e(r, 1.1, 3.0)}


REV_SHIM_GTR_CASES = tuple(f'shimmer_mid_A0{i}' for i in range(1, 7))  # real guitar, Shimmer on, revMix 35 %, decay 60 %


def _rev_shim_gtr_metrics(path, inp):
    """Shimmer on real guitar: least-squares dry gain g (lag 0) of output vs input over the first 30 s, then
    wet = energy(out − g·in) / energy(in), dB (fixes/reverb-shimmer-interp.md)."""
    x = decode_first(inp)
    y = decode_first(path)
    n = min(len(x), len(y), 30 * SR)
    exx = math.fsum(float(x[i]) * float(x[i]) for i in range(n))
    g = math.fsum(float(y[i]) * float(x[i]) for i in range(n)) / max(exx, 1e-30)
    res = math.fsum((float(y[i]) - g * float(x[i])) ** 2 for i in range(n))
    return {'shim_wet_db': 10.0 * math.log10(max(res, 1e-30) / max(exx, 1e-30)),
            'shim_dry_db': 20.0 * math.log10(max(abs(g), 1e-15))}


def reverb_cases(plan, scratch):
    out = []
    # 1. Anti-phase L=-R silence through buzzrig_render
    for cname, shim in (('stereo_reverb0_anti', 0), ('stereo_reverb1_anti', 100)):
        out.append({'case': cname, 'block': 'Reverb', 'input': str(SYN / 'S8s_anti.wav'), 'group': 'ANTI', 'mode': 'Stereo',
                    'params': {}, 'ref': str(RUN / 'raw/reference' / f'{cname}.wav'),
                    'ours_override': {'stereoIn': 1, 'postFxSecOn': 1, 'revOn': 1, 'revMix': 100,
                                      'revDecay': 5.0, 'revShimmer': shim, 'revDark': 0,
                                      'revLowCut': 40, 'revHighCut': 16000}})
    # 2. Predelay on 44.1 / 48 / 96 kHz
    imp_dir = Path(scratch) / 'rev-impulses'
    for sr in (44100, 48000, 96000):
        wav = _write_impulse_wav(imp_dir / f'imp_{sr}.wav', sr, sec=6.0)
        out.append({'case': f'rev_predelay_{sr}', 'block': 'Reverb', 'input': str(wav), 'group': 'PD', 'mode': 'Mono',
                    'params': {}, 'ref': None, 'native_sr': True, 'sr': sr,
                    'ours_override': {'stereoIn': 0, 'postFxSecOn': 1, 'revOn': 1, 'revMix': 100,
                                      'revDecay': 5.0, 'revShimmer': 0, 'revDark': 0,
                                      'revLowCut': 40, 'revHighCut': 16000}})
    # 3. Core RT60 & tail window energy V2 cases
    # 3b. Mix law: reverb_133_* (revMix 0/25/50/75 %, decay 50 %) + reverb_0_0.5 as the 100 % point
    # 3c. Shimmer wet level on real guitar: shimmer_mid_A01..A06
    wanted = {'reverb_0_0.5', 'reverb_0_1', 'reverb_1_0.5', 'reverb_1_1'} | set(REV_MIX_CASES) | set(REV_SHIM_GTR_CASES)
    for r in plan:
        if r['case'] in wanted and r['case'] not in REV_MIX_EXTRA:
            out.append(dict(r, ref=str(RUN / 'raw/reference' / f"{r['case']}.wav")))
    # Supplemental REAPER captures use the same S8 impulse, trimmed after the analysis window.
    base = next(r for r in out if r['case'] == 'reverb_133_0.75')
    for case, knob in REV_MIX_EXTRA.items():
        path = HERE / 'mix-reference' / f'{case}.wav'
        if not path.is_file():
            raise FileNotFoundError(path)
        out.append(dict(base, case=case, params={**base['params'], 133: knob / 100}, ref=str(path)))
    # 4. revDark=1 comparison case (same as reverb_0_0.5 except revDark=1)
    out.append({'case': 'rev_dark_1', 'block': 'Reverb', 'input': str(SYN / 'S8.wav'), 'group': 'DARK', 'mode': 'Mono',
                'params': {}, 'ref': None,
                'ours_override': {'stereoIn': 0, 'postFxSecOn': 1, 'revOn': 1, 'revMix': 100,
                                  'revDecay': 5.0, 'revShimmer': 0, 'revDark': 1,
                                  'revLowCut': 40, 'revHighCut': 16000}})
    return out


class ReverbBlock:
    """FdnShimmerReverb via build/buzzrig_render: L=-R silence, predelay 44.1/48/96k, RT60 BB + octaves, window energy, revDark, Mix law."""
    name = 'Reverb'
    default_cases = '.*'
    wants_ctx = True
    wants_ref_ctx = True
    cases = staticmethod(reverb_cases)
    _tsum = None
    _tail_csv = None

    @classmethod
    def _load_refs(cls):
        if cls._tsum is None:
            cls._tsum = {(r['case'], r['channel']): r for r in read_csv(RUN / 'metrics/tail-summary.csv')}
        if cls._tail_csv is None:
            tc = {}
            for r in read_csv(RUN / 'metrics/tail.csv'):
                if r['channel'] == 'L' and r['case'] in ('reverb_0_0.5', 'reverb_0_1', 'reverb_1_0.5', 'reverb_1_1'):
                    tc.setdefault(r['case'], []).append((float(r['start_ms']), float(r['rms_dbfs'])))
            for k in tc:
                tc[k].sort()
            cls._tail_csv = tc
        return cls._tsum, cls._tail_csv

    @staticmethod
    def applicable(row):
        return True

    @classmethod
    def ref_metrics(cls, case, inp, ours, ctx=None):
        if case.startswith('stereo_reverb'):
            l, r = decode_stereo(ctx['ref'])
            pk = max(max(abs(v) for v in l), max(abs(v) for v in r))
            return {'kind': 'anti', 'case': case, 'peak_db': 20.0 * math.log10(max(pk, 1e-15))}
        if case.startswith('rev_predelay_'):
            return {'kind': 'predelay', 'case': case, 'sr': ctx['row']['sr'], 'predelay_ms': REV_PREDELAY_TARGET_MS}
        if case == 'rev_dark_1':
            return {'kind': 'dark', 'case': case}
        if case in REV_MIX_CASES:
            return dict(_rev_mix_metrics(ctx['ref'], inp), kind='mix', case=case)
        if case in REV_SHIM_GTR_CASES:
            return dict(_rev_shim_gtr_metrics(ctx['ref'], inp), kind='shimgtr', case=case)
        tsum, tail_csv = cls._load_refs()
        m = _rev_tail_metrics(ctx['ref'])
        m['case'] = case
        m['rt60_bb_csv'] = float(tsum[(case, 'L')]['RT60_T20_s'])
        m['tail_csv'] = tail_csv[case]
        if case == REV_MIX_FULL:
            m.update(_rev_mix_metrics(ctx['ref'], inp))
        return m

    @staticmethod
    def cand_metrics(path, inp, ours, ctx=None):
        case = ctx['case']
        if case.startswith('stereo_reverb'):
            l, r = decode_stereo(path)
            pk = max(max(abs(v) for v in l), max(abs(v) for v in r))
            return {'kind': 'anti', 'case': case, 'peak_db': 20.0 * math.log10(max(pk, 1e-15))}
        if case.startswith('rev_predelay_'):
            sr, ch = CD.read_wav(str(path))
            onset = int(round(0.5 * sr))
            seg = ch[0][onset:]
            pk = max(abs(v) for v in seg)
            first = next((i for i, v in enumerate(seg) if abs(v) > 0.01 * pk), None)
            pd_ms = (first * 1000.0 / sr) if first is not None else float('nan')
            if sr != ctx['row']['sr']:
                raise ValueError(f"{case}: unexpected renderer rate {sr}")
            rt8 = _rev_tail_metrics(path, sr, onset_s=0.5)['rt60_oct'][8000]
            return {'kind': 'predelay', 'case': case, 'sr': sr, 'predelay_ms': pd_ms, 'rt8': rt8}
        if case in REV_MIX_CASES:
            return dict(_rev_mix_metrics(path, inp), kind='mix', case=case)
        if case in REV_SHIM_GTR_CASES:
            return dict(_rev_shim_gtr_metrics(path, inp), kind='shimgtr', case=case)
        m = _rev_tail_metrics(path)
        m['case'] = case
        if case == 'rev_dark_1':
            m['kind'] = 'dark'
        if case == REV_MIX_FULL:
            m.update(_rev_mix_metrics(path, inp))
        return m

    @staticmethod
    def _mix_rows(ref, cand, tol):
        """Dry gain per knob point (judged) + meta row carrying wet energies for aggregate()."""
        knob = REV_MIX_KNOB[ref['case']]
        t = tol[('rev_mix_dry_db', 'point', '', '')]
        d, ok = check(t['rule'], float(t['limit']), ref['mix_dry_db'], cand['mix_dry_db'])
        return [{'point': f'mix {knob}%', 'metric': 'rev_mix_dry_db', 'reference': ref['mix_dry_db'], 'candidate': cand['mix_dry_db'],
                 'delta': d, 'tolerance': tol_text(t), 'pass': ok},
                {'point': f'mix {knob}%', 'metric': 'mix_meta', 'reference': ref['mix_wet_e'], 'candidate': cand['mix_wet_e'],
                 'delta': None, 'tolerance': '', 'pass': '', 'mix': {'knob': knob, 'ref': ref['mix_wet_e'], 'cand': cand['mix_wet_e']}}]

    @staticmethod
    def compare(ref, cand, tol):
        rows = []
        if ref['kind'] == 'mix':
            return ReverbBlock._mix_rows(ref, cand, tol)
        if ref['kind'] == 'shimgtr':
            t = tol[('rev_shimmer_gtr_wet_db', 'point', '', '')]
            d, ok = check(t['rule'], float(t['limit']), ref['shim_wet_db'], cand['shim_wet_db'])
            return [{'point': 'wet/in', 'metric': 'rev_shimmer_gtr_wet_db', 'reference': ref['shim_wet_db'],
                     'candidate': cand['shim_wet_db'], 'delta': d, 'tolerance': tol_text(t), 'pass': ok}]
        if ref['kind'] == 'anti':
            t = tol[('mono_anti_silence_db', 'point', '', '')]
            rows.append({'point': 'LR', 'metric': 'mono_anti_silence_db', 'reference': ref['peak_db'], 'candidate': cand['peak_db'],
                         'delta': cand['peak_db'] - ref['peak_db'], 'tolerance': tol_text(t),
                         'pass': cand['peak_db'] <= float(t['limit'])})
            return rows
        if ref['kind'] == 'predelay':
            t = tol[('predelay_ms', 'point', '', '')]
            d, ok = check(t['rule'], float(t['limit']), ref['predelay_ms'], cand['predelay_ms'])
            rows.append({'point': f"{cand['sr']}Hz", 'metric': 'predelay_ms', 'reference': ref['predelay_ms'], 'candidate': cand['predelay_ms'], 'detail': cand,
                         'delta': d, 'tolerance': tol_text(t), 'pass': ok})
            return rows
        if ref['kind'] == 'dark':
            rows.append({'point': 'dark', 'metric': 'dark_mode_meta', 'reference': None, 'candidate': cand['hf_ratio_db'],
                         'delta': None, 'tolerance': '', 'pass': '', 'detail': cand})
            return rows
        # Tail case
        t_rt = tol[('rt60_pct', 'point', '', '')]
        d_rt, ok_rt = check(t_rt['rule'], float(t_rt['limit']), ref['rt60_bb_csv'], cand['rt60_bb'])
        rows.append({'point': 'BB', 'metric': 'rt60_pct', 'reference': ref['rt60_bb_csv'], 'candidate': cand['rt60_bb'],
                     'delta': d_rt, 'tolerance': tol_text(t_rt), 'pass': ok_rt, 'detail': cand})
        t_oct = tol[('rt60_octave_pct', 'point', '', '')]
        for fc in REV_OCTAVES:
            d_o, _ = check(t_oct['rule'], float(t_oct['limit']), ref['rt60_oct'][fc], cand['rt60_oct'][fc])
            rows.append({'point': f'{fc}Hz', 'metric': 'rt60_octave_pct', 'reference': ref['rt60_oct'][fc], 'candidate': cand['rt60_oct'][fc],
                         'delta': d_o, 'tolerance': tol_text(t_oct), 'pass': ''})
        # Normalized window energy E[100ms..1000ms) / E[100ms..end) vs metrics/tail.csv
        t_win = tol[('window_energy_pct', 'point', '', '')]
        t_lvl = tol[('tail_level_delta_db', 'point', '', '')]
        ref_rows = ref['tail_csv']
        n_win = min(len(ref_rows), len(cand['win_e']))
        e_ref = [10.0 ** (rdb / 10.0) for _, rdb in ref_rows[:n_win]]
        e_cand = cand['win_e'][:n_win]
        e_ref_tot = sum(e_ref[1:])
        e_cand_tot = sum(e_cand[1:])
        frac_ref = (100.0 * sum(e_ref[1:10]) / e_ref_tot) if e_ref_tot > 0 else float('nan')
        frac_cand = (100.0 * sum(e_cand[1:10]) / e_cand_tot) if e_cand_tot > 0 else float('nan')
        d_w, ok_w = check(t_win['rule'], float(t_win['limit']), frac_ref, frac_cand)
        rows.append({'point': '100-1000ms', 'metric': 'window_energy_pct', 'reference': frac_ref, 'candidate': frac_cand,
                     'delta': d_w, 'tolerance': tol_text(t_win), 'pass': ok_w})
        lvl_d = 10.0 * math.log10(max(e_cand_tot, 1e-30) / max(e_ref_tot, 1e-30))
        rows.append({'point': 'total', 'metric': 'tail_level_delta_db', 'reference': 0.0, 'candidate': lvl_d,
                     'delta': lvl_d, 'tolerance': tol_text(t_lvl), 'pass': ''})
        if 'mix_dry_db' in ref and 'mix_dry_db' in cand:
            rows += ReverbBlock._mix_rows(ref, cand, tol)
        return rows

    @staticmethod
    def aggregate(rows, tol):
        out = []
        # Compare identical native-rate impulses against the 48 kHz renderer.
        rt8 = {r['detail']['sr']: r['detail']['rt8'] for r in rows if r['metric'] == 'predelay_ms'}
        if 48000 in rt8:
            t = tol[('rev_rate_rt60_8k_pct', 'aggregate', '', '')]
            for sr in sorted(rt8.keys() - {48000}):
                d, ok = check(t['rule'], float(t['limit']), rt8[48000], rt8[sr])
                out.append({'point': f'{sr}/48000', 'metric': 'rev_rate_rt60_8k_pct',
                            'reference': rt8[48000], 'candidate': rt8[sr], 'delta': d,
                            'tolerance': tol_text(t), 'pass': ok})
        d0 = next((r['detail'] for r in rows if r['case'] == 'reverb_0_0.5' and 'detail' in r), None)
        d1 = next((r['detail'] for r in rows if r['case'] == 'rev_dark_1' and 'detail' in r), None)
        if d0 and d1:
            hf_d = d1['hf_ratio_db'] - d0['hf_ratio_db']
            t_hf = tol[('rev_dark_hf_delta_db', 'aggregate', '', '')]
            out.append({'point': 'dark1-dark0', 'metric': 'rev_dark_hf_delta_db', 'reference': d0['hf_ratio_db'],
                        'candidate': d1['hf_ratio_db'], 'delta': hf_d, 'tolerance': tol_text(t_hf),
                        'pass': hf_d <= float(t_hf['limit'])})
            r0_8k, r1_8k = d0['rt60_8k_fft'], d1['rt60_8k_fft']
            ratio_8k = (r1_8k / r0_8k) if (r0_8k and not math.isnan(r0_8k) and not math.isnan(r1_8k)) else float('nan')
            t_r8 = tol[('rev_dark_rt60_8k_ratio', 'aggregate', '', '')]
            out.append({'point': '8k_fft_ratio', 'metric': 'rev_dark_rt60_8k_ratio', 'reference': r0_8k,
                        'candidate': r1_8k, 'delta': ratio_8k, 'tolerance': tol_text(t_r8),
                        'pass': (ratio_8k <= float(t_r8['limit'])) if not math.isnan(ratio_8k) else False})
        # Mix law: wet energy relative to the revMix=100 % case (reverb_0_0.5), reference vs candidate
        mx = {r['mix']['knob']: r['mix'] for r in rows if r.get('metric') == 'mix_meta' and 'mix' in r}
        if 100 in mx:
            t_w = tol[('rev_mix_wet_rel_db', 'aggregate', '', '')]
            f = mx[100]
            for knob in sorted(k for k in mx if k != 100):
                rw = max(-100.0, 10.0 * math.log10(max(mx[knob]['ref'], 1e-30) / max(f['ref'], 1e-30)))
                cw = max(-100.0, 10.0 * math.log10(max(mx[knob]['cand'], 1e-30) / max(f['cand'], 1e-30)))
                d, ok = check(t_w['rule'], float(t_w['limit']), rw, cw)
                out.append({'point': f'mix {knob}%', 'metric': 'rev_mix_wet_rel_db', 'reference': rw, 'candidate': cw,
                            'delta': d, 'tolerance': tol_text(t_w), 'pass': ok})
        fails = sum(1 for r in rows + out if r['pass'] is False)
        judged = sum(1 for r in rows + out if r['pass'] != '')
        out.append({'point': '*', 'metric': 'failed_points', 'reference': 0.0, 'candidate': float(fails), 'delta': float(fails),
                    'tolerance': f'0 из {judged}', 'pass': fails == 0})
        return out

    @staticmethod
    def summary(results):
        L = ['## Кейсы Reverb', '', '| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |', '|---|---|---|---:|---:|---:|---|---|']
        for r in results:
            if r['case'] != '*' and r['metric'] not in ('dark_mode_meta', 'mix_meta'):
                L.append(f"| {r['case']} | {r['point']} | {r['metric']} | {f2(r['reference'])} | {f2(r['candidate'])} | {f2(r['delta'])} | {r['tolerance']} | {fmt(r['pass'])} |")
        return L


# ---------------------------------------------------------------- coverage blocks: OD, DRT, PHSR, CHR, WOW, OCT, AmpCab
# Ported from fixes/mod-od-drt.md, fixes/od-drt-amp-cab.md, fixes/modulation.md, fixes/cab.md,
# fixes/routing-doubler-oct.md, fixes/pitch-di-wow-oct.md and v2/analyze_{modulation,amp_stage3,mics,voices,v2}.py.
REF_DIR = RUN / 'raw/reference'
_COV_SEGS = None
_COV_MOD = None
_COV_AS = None
_COV_MICS = None
_COV_SKIP = re.compile(r'(_repeat|_r\d)$')


def _cov_segments(stem):
    """stem -> [(start, end, hz, level_db or None)] tone segments of segments.csv (single tone only)."""
    global _COV_SEGS
    if _COV_SEGS is None:
        _COV_SEGS = {}
        for r in read_csv(SYN / 'segments.csv'):
            m = re.match(r'\[([\d.]+)\] (-?\d+) dBFS', r['description'])
            if m:
                _COV_SEGS.setdefault(r['input'], []).append((int(r['start_sample']), int(r['end_sample']), float(m.group(1)), int(m.group(2))))
    return _COV_SEGS.get(stem, [])


def _cov_import(name):
    import importlib.util
    spec = importlib.util.spec_from_file_location(name, G / 'v2' / f'{name}.py')
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def mod_lib():
    """(analyze_modulation module, native lib). The dylib is cached in /tmp by the module itself."""
    global _COV_MOD
    if _COV_MOD is None:
        m = _cov_import('analyze_modulation')
        _COV_MOD = (m, m.load_native_lib())
    return _COV_MOD


def amp_lib():
    global _COV_AS
    if _COV_AS is None:
        _COV_AS = _cov_import('analyze_amp_stage3')
    return _COV_AS


def mics_lib():
    """Functions of analyze_mics.py (everything above its 'cases = sorted(' line), like analyze_positions.py."""
    global _COV_MICS
    if _COV_MICS is None:
        ns = {'__name__': 'analyze_mics_functions', '__file__': str(G / 'v2/analyze_mics.py')}
        src = (G / 'v2/analyze_mics.py').read_text().split('cases = sorted(')[0]
        exec(compile(src, 'analyze_mics_functions', 'exec'), ns)  # noqa: S102 (own analysis script)
        _COV_MICS = ns
    return _COV_MICS


def _cov_basic(l, r):
    s = sum(l) + sum(r)
    nonfin = 0 if math.isfinite(s) else sum(1 for x in (l, r) for v in x if not math.isfinite(v))
    pk = max(max(map(abs, l)), max(map(abs, r))) if not nonfin else float('nan')
    return {'nonfinite': nonfin, 'peak_dbfs': A.db(pk) if not nonfin else float('nan'), 'rms_l_dbfs': A.db(A.rms(l)) if not nonfin else float('nan')}


def _cov_s3(x):
    """S3 tone segments as in analyze_v2.measure: RMS of the segment, fundamental and H2..H10 (dBc) on [25 %; end−240]."""
    out = {}
    for st, en, hz, lvl in _cov_segments('S3'):
        t0, t1 = (st + int((en - st) * .25)) / SR, (en - 240) / SR
        fund = A.amplitude(x, hz, t0, t1)
        hs = [A.amplitude(x, hz * h, t0, t1) if hz * h < 24000 else 0.0 for h in range(2, 11)]
        d = {'rms': A.db(A.rms(x[st:en])), 'fund': A.db(fund)}
        if fund > 1e-8:
            d['thd'] = A.db(math.sqrt(sum(v * v for v in hs)) / fund)
            d['h2'], d['h3'], d['h4'] = (A.db(hs[i] / fund) for i in range(3))
        out[(hz, lvl)] = d
    return out


def _cov_imd(x):
    """S5 two-tone pairs as in analyze_voices.py: combination lines relative to the strongest fundamental, dBc."""
    import ast
    out = {}
    for r in read_csv(SYN / 'segments.csv'):
        if r['input'] != 'S5':
            continue
        m = re.match(r'(\[.*\]) ', r['description'])
        freqs = ast.literal_eval(m.group(1)) if m else []
        if len(freqs) != 2:
            continue
        p, q = freqs
        t = int(r['start_sample']) / SR + .5
        lines = {abs(p - q), p + q, abs(2 * p - q), abs(2 * q - p), 2 * p + q, 2 * q + p}
        lines = {v for v in lines if v > 0 and all(abs(v - f * h) > .25 for f in freqs for h in range(1, 11))}
        fund = max(A.amplitude(x, p, t, t + 3), A.amplitude(x, q, t, t + 3))
        for hz in sorted(lines):
            out[(f'{p}+{q}', int(r['start_sample']), hz)] = A.db(A.amplitude(x, hz, t, t + 3) / max(fund, 1e-12))
    return out


def _cov_plan_rows(plan, blocks, extra=None):
    """Plan rows of the given reference blocks (repeats skipped) with mapped parameters in ours_override."""
    rows = [r for r in plan if r['block'] in blocks and not _COV_SKIP.search(r['case'])]
    settings, mapping = load_settings({r['case'] for r in rows}), load_mapping()
    out = []
    for r in rows:
        ours, _ = map_case(r, settings, mapping)
        ours.update(extra or {})
        out.append(dict(r, ref=str(REF_DIR / f"{r['case']}.wav"), ours_override=ours, cov={'kind': 'plan'}))
    return out


def _cov_fixed():
    out = {}
    for m in load_mapping():
        if m['ref_scale'] == 'fixed':
            out[m['our_id']] = 0 if m['our_expr'] == 'input_mode' else float(m['our_expr'])
    return out


def _cov_alloc_row(block, inp, ours):
    o = dict(_cov_fixed(), **ours)
    o['_extra_args'] = ['--alloc-check']
    return {'case': f'{block.lower()}_alloc_check', 'block': block, 'input': str(inp), 'group': 'ALLOC', 'mode': 'Mono',
            'params': {}, 'ref': None, 'ours_override': o, 'cov': {'kind': 'alloc'}}


def _cov_alloc_metrics(path):
    log = Path(str(path) + '.log')
    vals = {}
    if log.exists():
        for line in log.read_text(errors='replace').splitlines():
            p = line.split('\t')
            if len(p) == 2 and p[0].startswith('alloc_check_'):
                vals[p[0]] = float(p[1])
    return {'kind': 'alloc', 'probe': vals.get('alloc_check_probe_active'), 'new_calls': vals.get('alloc_check_new_calls'),
            'blocks_with_alloc': vals.get('alloc_check_blocks_with_alloc'), 'blocks_total': vals.get('alloc_check_blocks_total')}


def _cov_tol_text(t):
    if t['rule'] == 'value_ge':
        s = f"≥{t['limit']}"
    elif t['rule'] == 'sign_match':
        s = f"знак как у эталона, |cand|≥{t['limit']}"
    elif t['limit'] == '':
        return 'info'
    else:
        return tol_text(t)
    return s + ('' if t['status'] == 'active' else ' (info)')


def _cov_tol(tol, metric):
    t = tol.get((metric, 'point', '', '')) or tol.get((metric, 'aggregate', '', ''))
    if t is None:
        raise KeyError(f'нет допуска для {metric}')
    return t


def _cov_row(point, metric, ref, cand, tol, delta=None, ok=None, info=False):
    """One result row. ok=None -> computed from the tolerance rule; info=True -> reported, not judged."""
    t = _cov_tol(tol, metric)
    judged = (t['status'] == 'active') and not info
    bad = cand is None or (isinstance(cand, float) and math.isnan(cand))
    if ok is None and judged and t['limit'] != '':
        lim = float(t['limit'])
        if bad:
            ok = False
        elif t['rule'] in ('value_le', 'value_ge'):
            delta = cand - ref if ref is not None else None
            ok = cand <= lim if t['rule'] == 'value_le' else cand >= lim
        else:
            delta, ok = check(t['rule'], lim, ref, cand)
    if delta is None and ref is not None and not bad:
        delta = cand - ref
    txt = _cov_tol_text(t)
    if info and t['status'] == 'active':
        txt += ' (info)'
    return {'point': point, 'metric': metric, 'reference': ref, 'candidate': cand, 'delta': delta, 'tolerance': txt,
            'pass': bool(ok) if judged else ''}


def _cov_direction(point, metric, rr, cc, tol, min_ref):
    """Direction of a knob law: sign of the candidate change equals the reference sign (judged only if |ref| >= min_ref)."""
    t = _cov_tol(tol, metric)
    ok = None
    if rr is not None and cc is not None and abs(rr) >= min_ref:
        ok = (rr > 0) == (cc > 0) and abs(cc) >= float(t['limit'] or 0)
    return _cov_row(point, metric, rr, cc, tol, delta=(cc - rr) if (rr is not None and cc is not None) else None, ok=ok, info=ok is None)


def _cov_common_rows(ref, cand, tol):
    rows = [_cov_row('LR', 'nonfinite', 0.0, float(cand['basic']['nonfinite']), tol)]
    if 'peak_dbfs' in {k for (k, _, _, _) in tol}:
        rows.append(_cov_row('LR', 'peak_dbfs', ref.get('basic', {}).get('peak_dbfs'), cand['basic']['peak_dbfs'], tol))
    if ref.get('basic') and cand['basic'].get('rms_l_dbfs') is not None:
        rows.append(_cov_row('L', 'level_delta_db', ref['basic']['rms_l_dbfs'], cand['basic']['rms_l_dbfs'], tol, info=True))
    return rows


def _cov_alloc_rows(cand, tol):
    ok = cand['probe'] == 1 and cand['new_calls'] == 0 and cand['blocks_with_alloc'] == 0
    return [_cov_row('processBlock', 'alloc_new_calls', 0.0, cand['new_calls'], tol, delta=cand['new_calls'], ok=ok)]


def _cov_failed(rows, out):
    fails = sum(1 for r in rows + out if r['pass'] is False)
    judged = sum(1 for r in rows + out if r['pass'] != '')
    out.append({'point': '*', 'metric': 'failed_points', 'reference': 0.0, 'candidate': float(fails), 'delta': float(fails),
                'tolerance': f'0 из {judged}', 'pass': fails == 0})
    return out


def _cov_summary(title):
    def summary(results):
        head = ['| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |', '|---|---|---|---:|---:|---:|---|---|']
        L = [f'## Агрегаты {title} по точкам', ''] + head
        for r in results:
            if r['case'] == '*':
                L.append(f"| * | {r['point']} | {r['metric']} | {f2(r['reference'])} | {f2(r['candidate'])} | {f2(r['delta'])} | {r['tolerance']} | {fmt(r['pass'])} |")
        L += ['', f'## Кейсы {title}', ''] + head
        for r in results:
            if r['case'] != '*' and r['metric'] != 'align_env':
                L.append(f"| {r['case']} | {r['point']} | {r['metric']} | {f2(r['reference'])} | {f2(r['candidate'])} | {f2(r['delta'])} | {r['tolerance']} | {fmt(r['pass'])} |")
        return L
    return staticmethod(summary)


class CovBlock:
    """Common skeleton: ref/cand metrics are dicts with 'kind'; compare/aggregate per subclass."""
    default_cases = '.*'
    wants_ctx = True
    wants_ref_ctx = True

    @staticmethod
    def applicable(row):
        return True

    @classmethod
    def ref_metrics(cls, case, inp, ours, ctx=None):
        row = ctx['row']
        kind = row['cov']['kind']
        if kind == 'alloc':
            return {'kind': 'alloc', 'case': case}
        m = cls.measure(ctx['ref'], row, inp, ref=True) if ctx.get('ref') else cls.ref_from_csv(row)
        m['case'], m['row'] = case, {k: row[k] for k in ('case', 'input', 'params', 'cov', 'ours_override') if k in row}
        return m

    @classmethod
    def cand_metrics(cls, path, inp, ours, ctx=None):
        row = ctx['row']
        if row['cov']['kind'] == 'alloc':
            return _cov_alloc_metrics(path)
        m = cls.measure(str(path), row, inp, ref=False)
        m['case'] = ctx['case']
        return m

    @classmethod
    def compare(cls, ref, cand, tol):
        if ref['kind'] == 'alloc':
            return _cov_alloc_rows(cand, tol)
        return _cov_common_rows(ref, cand, tol) + cls.compare_kind(ref, cand, tol)

    @staticmethod
    def ref_from_csv(row):
        raise NotImplementedError


# ------------------------------------------------ OD / DRT
class DriveBlock(CovBlock):
    """OverdrivePedal / DistortionPedal: Level law, Tone direction, harmonic symmetry, compression/THD/IMD (info), NaN, alloc."""
    pidx = None          # first reference index of the pedal (17 OD, 21 DRT)
    ours_on = None

    @classmethod
    def cases(cls, plan):
        rows = _cov_plan_rows(plan, (cls.name,))
        k = cls.pidx
        on = {'preFxSecOn': 1, cls.ours_on: 1}
        knobs = {'OD': {'odDrive': 10, 'odTone': 10, 'odLevel': 5}, 'DRT': {'drtDist': 10, 'drtFilter': 0, 'drtLevel': 5}}[cls.name]
        rows.append(_cov_alloc_row(cls.name, SYN / 'S3.wav', dict(on, **knobs)))
        for r in rows:
            r['cov']['drive'] = r['params'].get(k + 1)
            r['cov']['level'] = r['params'].get(k + 2)
            r['cov']['tone'] = r['params'].get(k + 3)
        return rows

    @staticmethod
    def measure(path, row, inp, ref):
        l, r = A.decode(path)
        m = {'kind': 'plan', 'basic': _cov_basic(l, r), 'stem': Path(row['input']).stem}
        if m['basic']['nonfinite']:
            return m
        if m['stem'] == 'S3':
            m['s3'] = _cov_s3(l)
        elif m['stem'] == 'S5':
            m['imd'] = _cov_imd(l)
        return m

    @classmethod
    def compare_kind(cls, ref, cand, tol):
        rows = []
        cov = ref['row']['cov']
        if 's3' in ref and 's3' in cand:
            keys = [k for k in ref['s3'] if k in cand['s3']]
            d_rms = [abs(cand['s3'][k]['rms'] - ref['s3'][k]['rms']) for k in keys if ref['s3'][k]['rms'] > -100]
            rows.append(_cov_row('S3', 'seg_rms_abs_delta_median_db', 0.0, statistics.median(d_rms) if d_rms else float('nan'), tol, info=True))
            d_thd = [cand['s3'][k]['thd'] - ref['s3'][k]['thd'] for k in keys if 'thd' in ref['s3'][k] and 'thd' in cand['s3'][k]]
            if d_thd:
                rows.append(_cov_row('S3', 'thd_delta_median_db', 0.0, statistics.median(d_thd), tol, info=True))
            comp = lambda s: (s[(220.0, -3)]['rms'] - s[(220.0, -60)]['rms']) - 57.0  # noqa: E731
            if (220.0, -3) in ref['s3'] and (220.0, -3) in cand['s3']:
                rows.append(_cov_row('220Hz −60→−3', 'compression_db', comp(ref['s3']), comp(cand['s3']), tol, info=True))
            if cov.get('level') == 0:
                mx = max(v['rms'] for v in cand['s3'].values())
                rows.append(_cov_row('S3', 'level0_silence_dbfs', max(v['rms'] for v in ref['s3'].values()), mx, tol))
            rows[-1]['detail'] = {'s3_ref': ref['s3'], 's3_cand': cand['s3'], 'cov': cov}
        if 'imd' in ref and 'imd' in cand:
            d = [abs(cand['imd'][k] - ref['imd'][k]) for k in ref['imd'] if k in cand['imd'] and ref['imd'][k] > -80]
            rows.append(_cov_row('S5', 'imd_abs_delta_median_db', 0.0, statistics.median(d) if d else float('nan'), tol, info=True))
        return rows

    @classmethod
    def aggregate(cls, rows, tol):
        out = []
        det = {r['case']: r['detail'] for r in rows if 'detail' in r}
        med = lambda v: statistics.median(v) if v else float('nan')  # noqa: E731

        def law(s_v, s_b):
            return med([s_v[k]['rms'] - s_b[k]['rms'] for k in s_b if k in s_v and s_b[k]['rms'] > -100 and s_v[k]['rms'] > -100])

        # Level law: level v vs level 0.25 at the same drive (reference "base 25 % = 0 dB")
        for drive in (0.25, 0.75):
            base = next((d for d in det.values() if d['cov'].get('drive') == drive and d['cov'].get('level') == 0.25), None)
            if not base:
                continue
            for lv in (0.5, 0.75, 1.0):
                d = next((d for d in det.values() if d['cov'].get('drive') == drive and d['cov'].get('level') == lv), None)
                if d:
                    out.append(_cov_row(f'drive {drive:g}, level {lv:g}', 'level_law_db', law(d['s3_ref'], base['s3_ref']),
                                        law(d['s3_cand'], base['s3_cand']), tol))
        # Tone direction: HF tilt (4 kHz − 220 Hz at −36 dBFS) at tone/filter 1 minus at 0, same drive
        tilt = lambda s: s[(4000.0, -36)]['rms'] - s[(220.0, -36)]['rms']  # noqa: E731
        for drive in (0.0, 0.5, 1.0):
            t0 = next((d for d in det.values() if d['cov'].get('drive') == drive and d['cov'].get('tone') == 0 and d['cov'].get('level') == 0.5), None)
            t1 = next((d for d in det.values() if d['cov'].get('drive') == drive and d['cov'].get('tone') == 1 and d['cov'].get('level') == 0.5), None)
            if t0 and t1:
                rr, cc = tilt(t1['s3_ref']) - tilt(t0['s3_ref']), tilt(t1['s3_cand']) - tilt(t0['s3_cand'])
                out.append(_cov_direction(f'drive {drive:g}', 'tone_direction_db', rr, cc, tol, min_ref=2.0))
        # Harmonic symmetry: max H2 over all S3 220 Hz / 1 kHz segments with output fundamental > −90 dBFS
        def h2max(key):
            v = [s['h2'] for d in det.values() for (hz, _), s in d[key].items() if hz in (220.0, 1000.0) and 'h2' in s and s['fund'] > -90]
            return max(v) if v else float('nan')
        if det:
            out.append(_cov_row('S3 220/1000 Hz', 'even_h2_max_dbc', h2max('s3_ref'), h2max('s3_cand'), tol))
        return _cov_failed(rows, out)


class ODBlock(DriveBlock):
    name = 'OD'
    pidx = 17
    ours_on = 'odOn'
    summary = _cov_summary('OD')


class DRTBlock(DriveBlock):
    name = 'DRT'
    pidx = 21
    ours_on = 'drtOn'
    summary = _cov_summary('DRT')


# ------------------------------------------------ Phaser / Chorus
def _rate_hint(row):
    o = row.get('ours_override', {})
    return float(o.get('phsrRate', o.get('chrRate', 0.5)))


class PHSRBlock(CovBlock):
    """PhaserPedal: LFO rate, notch count, N1/N2 ranges, rate narrowing, notch depth / peak / N2:N1 (analyze_modulation.run_phaser), DI level (info), NaN, alloc."""
    name = 'PHSR'
    summary = _cov_summary('PHSR')
    # The reference phaser has only Rate; ours at full depth/mix as in fixes/modulation.md §3
    EXTRA = {'phsrDepth': 10, 'phsrFb': 5.5, 'phsrMix': 10}
    # Above this LFO rate run_phaser uses Nfft 512 (94 Hz bins): the lower sweep bounds (N1 ~100 Hz, N2 ~500 Hz)
    # are not resolved (reference at 10 Hz: n2_min == n1_max == 570.8 Hz) -> mins reported as info (fixes/phaser-ref.md)
    MIN_BOUNDS_MAX_RATE = 3.0

    @staticmethod
    def prepare():
        mod_lib()

    @classmethod
    def cases(cls, plan):
        rows = _cov_plan_rows(plan, ('Phaser',), cls.EXTRA)
        rows.append(_cov_alloc_row('PHSR', SYN / 'S7_noise.wav', dict({'preFxSecOn': 1, 'phsrOn': 1, 'phsrRate': 10}, **cls.EXTRA)))
        return rows

    @staticmethod
    def _active_len(dry, sr):
        """Samples up to the end of the excitation + 1 s (run_phaser stops 1 s before the end). Without this the
        trailing silence of the recordings (baseline_S7_noise: 3 s, S7_noise: 2 s) enters the p01 bounds."""
        i = len(dry) - 1
        while i > 0 and abs(dry[i]) <= 1e-4:
            i -= 1
        return min(len(dry), i + 1 + sr)

    @classmethod
    def measure(cls, path, row, inp, ref):
        M, lib = mod_lib()
        l, r, sr = M.decode_stereo_f32(Path(path))
        m = {'kind': 'plan', 'basic': _cov_basic(l, r)}
        if m['basic']['nonfinite'] or Path(row['input']).stem != 'S7_noise':
            return m
        dry = M.decode_stereo_f32(REF_DIR / 'baseline_S7_noise.wav' if ref else Path(row['input']))[0]
        n = min(len(l), cls._active_len(dry, sr))
        m['ph'] = M.run_phaser(lib, dry[:n], l[:n], sr, _rate_hint(row))
        m['rate'] = _rate_hint(row)
        m['corr'] = M.run_stereo(lib, l, r, sr, False)['corr_lr']
        return m

    @classmethod
    def compare_kind(cls, ref, cand, tol):
        rows = []
        if 'ph' not in ref or 'ph' not in cand:
            return rows
        p, q = ref['ph'], cand['ph']
        fast = cand.get('rate', 0.0) > cls.MIN_BOUNDS_MAX_RATE
        rows.append(_cov_row('LFO', 'lfo_hz', p['lfo_hz'], q['lfo_hz'], tol))
        rows.append(_cov_row('notches', 'avg_notches', p['avg_notches'], q['avg_notches'], tol))
        for k in ('n1_min_hz', 'n1_max_hz', 'n2_min_hz', 'n2_max_hz'):
            d = math.log2(q[k] / p[k]) if p[k] > 0 and q[k] > 0 else float('nan')
            t = _cov_tol(tol, 'notch_range_oct')
            if fast and k.endswith('_min_hz'):
                rows.append(_cov_row(k, 'notch_range_oct', p[k], q[k], tol, delta=d, info=True))
                continue
            ok = (not math.isnan(d)) and abs(d) <= float(t['limit'])
            rows.append(_cov_row(k, 'notch_range_oct', p[k], q[k], tol, delta=d, ok=ok))
        rows.append(_cov_row('N2', 'notch_depth_db', p['n2_depth_med_db'], q['n2_depth_med_db'], tol))
        rows.append(_cov_row('N1..N2', 'inter_peak_db', p['inter_peak_med_db'], q['inter_peak_med_db'], tol))
        rows.append(_cov_row('N2/N1', 'n2_n1_ratio', p['n2_n1_ratio_med'], q['n2_n1_ratio_med'], tol))
        rows.append(_cov_row('L/R', 'corr_lr', ref['corr'], cand['corr'], tol))
        return rows

    @staticmethod
    def aggregate(rows, tol):
        """Rate narrowing: log2(N1/N2 max of the case / max of the slowest case), cand vs ref, per case."""
        out = []
        rate = {}
        for r in rows:
            mm = re.search(r'phsrRate=([\d.]+)', r.get('params', ''))
            if mm and r['case'] != '*':
                rate[r['case']] = float(mm.group(1))
        mx = {(r['case'], r['point']): (r['reference'], r['candidate']) for r in rows
              if r['metric'] == 'notch_range_oct' and r['point'] in ('n1_max_hz', 'n2_max_hz')}
        cases = sorted({c for c, _ in mx if c in rate}, key=lambda c: rate[c])
        if len(cases) >= 2:
            base = cases[0]
            for c in cases[1:]:
                for k in ('n1_max_hz', 'n2_max_hz'):
                    (r0, c0), (r1, c1) = mx.get((base, k), (None, None)), mx.get((c, k), (None, None))
                    if not all(v and v > 0 for v in (r0, c0, r1, c1)):
                        continue
                    nr, nc = math.log2(r1 / r0), math.log2(c1 / c0)
                    row = _cov_row(f'{c} {k} / {base}', 'sweep_narrow_oct', nr, nc, tol)
                    out.append(row)
        return _cov_failed(rows, out)


class CHRBlock(CovBlock):
    """ChorusPedal: LFO rate, dry gain, wet/dry (Mix law), feedback g2/gW, carrier level on tone; depth/stereo info; NaN, alloc."""
    name = 'CHR'
    summary = _cov_summary('CHR')

    @staticmethod
    def prepare():
        mod_lib()

    @classmethod
    def cases(cls, plan):
        rows = _cov_plan_rows(plan, ('Chorus',))
        rows.append(_cov_alloc_row('CHR', SYN / 'S7_noise.wav', {'preFxSecOn': 1, 'chrOn': 1, 'chrRate': 10, 'chrDepth': 10, 'chrFb': 10, 'chrMix': 10}))
        return rows

    @staticmethod
    def measure(path, row, inp, ref):
        M, lib = mod_lib()
        l, r, sr = M.decode_stereo_f32(Path(path))
        stem = Path(row['input']).stem
        m = {'kind': 'plan', 'basic': _cov_basic(l, r), 'stem': stem}
        if m['basic']['nonfinite']:
            return m
        st = M.run_stereo(lib, l, r, sr, stem.startswith('S1'))
        m['corr'] = st['corr_lr']
        if stem == 'S7_noise':
            dry = M.decode_stereo_f32(REF_DIR / 'baseline_S7_noise.wav' if ref else Path(row['input']))[0]
            m['ch'] = M.run_chorus_noise(lib, dry, l, sr)
        elif stem == 'S7_tone':
            m['tone'] = M.run_chorus_tone(lib, l, sr)
        elif stem.startswith('S1'):
            m['imp'] = st
        return m

    @staticmethod
    def compare_kind(ref, cand, tol):
        rows = []
        prm = ref['row']['params']
        depth, mix = prm.get(29, 0.5), prm.get(31, 1.0)
        base_cfg = all(prm.get(k) == 0.5 for k in (28, 29, 30))  # carrier level judged on the Mix sweep (base delay is ours)
        if 'ch' in ref and 'ch' in cand:
            p, q = ref['ch'], cand['ch']
            rows.append(_cov_row('LFO', 'lfo_hz', p['lfo_hz'], q['lfo_hz'], tol, info=depth == 0 or mix == 0))
            rows.append(_cov_row('dry', 'g_dry', p['g_dry'], q['g_dry'], tol))
            a, b = p['wet_dry_rms_ratio'], q['wet_dry_rms_ratio']
            if a > 0.05 and b > 0:
                rows.append(_cov_row('wet/dry', 'wet_dry_db', A.db(a), A.db(b), tol))
            else:
                rows.append(_cov_row('wet/dry', 'wet_dry_lin', a, b, tol))
            rows.append(_cov_row('feedback', 'g2_over_gw', p['g2_over_gw_mean'], q['g2_over_gw_mean'], tol))
            rows.append(_cov_row('LFO', 'lfo_amp_ms', p['lfo_amp_ms'], q['lfo_amp_ms'], tol, info=True))
            rows.append(_cov_row('delay', 'base_delay_ms', p['base_delay_ms'], q['base_delay_ms'], tol, info=True))
        if 'tone' in ref and 'tone' in cand:
            rows.append(_cov_row('997 Hz', 'carrier_dbfs', ref['tone']['carrier_dbfs'], cand['tone']['carrier_dbfs'], tol, info=not base_cfg))
            rows.append(_cov_row('sideband', 'dom_sb_df_hz', ref['tone']['dom_sb_df_hz'], cand['tone']['dom_sb_df_hz'], tol, info=True))
        if 'imp' in ref and 'imp' in cand:
            rows.append(_cov_row('echo1', 'imp_echo1_dt_ms', ref['imp']['imp_echo1_dt_ms'], cand['imp']['imp_echo1_dt_ms'], tol, info=True))
        if 'corr' in ref and 'corr' in cand:
            rows.append(_cov_row('L/R', 'corr_lr', ref['corr'], cand['corr'], tol, info=True))
        return rows

    @staticmethod
    def aggregate(rows, tol):
        return _cov_failed(rows, [])


# ------------------------------------------------ WOW
WOW_NOMINAL = {0: lambda p: -12 + 24 * p / 100, 1: lambda p: 12 * p / 100, 2: lambda p: 24 * p / 100}


class WOWBlock(CovBlock):
    """WOW pedal on S2_wow: semitone curve (cents vs nominal), level; Fatso (other range) and Mix (reference ignores it) — info."""
    name = 'WOW'
    summary = _cov_summary('WOW')

    @classmethod
    def cases(cls, plan):
        rows = _cov_plan_rows(plan, ('WOW',))
        rows.append(_cov_alloc_row('WOW', SYN / 'S2_wow.wav', {'pitchSecOn': 1, 'wowOn': 1, 'wowMode': 0, 'wowPedal': 70, 'wowMix': 100}))
        return rows

    @staticmethod
    def measure(path, row, inp, ref):
        l, r = A.decode(path)
        m = {'kind': 'plan', 'basic': _cov_basic(l, r)}
        if m['basic']['nonfinite'] or Path(row['input']).stem != 'S2_wow':
            return m
        segs = {}
        for st, en, hz, _ in _cov_segments('S2_wow'):
            f, _, _ = A.peak_metrics(l, (st + int((en - st) * .25)) / SR)
            segs[hz] = {'shift': 12 * math.log2(f / hz) if f > 0 else float('nan'), 'rms': A.db(A.rms(l[st:en]))}
        m['segs'] = segs
        return m

    @staticmethod
    def compare_kind(ref, cand, tol):
        rows = []
        if 'segs' not in ref or 'segs' not in cand:
            return rows
        p = ref['row']['params']
        mode, pedal, mix = int(round(p.get(11, 0) * 2)), p.get(9, 0) * 100, p.get(10, 1) * 100
        info = mode == 0 or mix < 100
        nom = WOW_NOMINAL[mode](pedal)
        for hz in sorted(ref['segs']):
            a, b = ref['segs'][hz], cand['segs'].get(hz)
            if not b:
                continue
            if info:
                rows.append(_cov_row(f'{hz:g} Hz', 'shift_cents', a['shift'] * 100, b['shift'] * 100, tol, info=True))
            else:
                rows.append(_cov_row(f'{hz:g} Hz (ном. {nom:+.2f} st)', 'shift_cents', (a['shift'] - nom) * 100, (b['shift'] - nom) * 100, tol))
            rows.append(_cov_row(f'{hz:g} Hz', 'seg_rms_db', a['rms'], b['rms'], tol, info=info))
        return rows

    @staticmethod
    def aggregate(rows, tol):
        return _cov_failed(rows, [])


# ------------------------------------------------ OCT
OCT_HZ = (41.2, 55, 61.74, 73.42, 82.41, 110, 147, 220, 440, 880, 1760, 3520)
OCT_VOICE = {13: 'oct1', 14: 'oct2', 15: 'direct'}


OCT_ALIGN_HZ = (220, 440, 880, 1760, 3520)


def _oct_onset_ms(x, st, f_out):
    """Onset of a S2 tone (ms from segment start): trailing RMS over one output period reaches −6 dB of steady level,
    corrected by −W/4 (unbiased for a step onset), hop 0.25 ms."""
    w = max(8, int(round(SR / f_out)))
    steady = A.rms(x[st + int(.3 * SR):st + int(.3 * SR) + 20 * w])
    if steady <= 1e-9:
        return float('nan')
    thr2 = (0.5 * steady) ** 2 * w
    acc = 0.0
    lo, hi = st - int(.01 * SR), st + int(.2 * SR)
    for i in range(lo, hi):
        acc += x[i] * x[i]
        if i - w >= lo:
            acc -= x[i - w] * x[i - w]
        if i - lo >= w and acc >= thr2:
            return 1000.0 * ((i - st) - w / 4) / SR
    return float('nan')


class OCTBlock(CovBlock):
    """OCT Dry/Oct1/Oct2 on S2_-18 (metrics/oct-voices.csv method): voice levels, linear law, silence, alignment of voice onsets; NaN, alloc."""
    name = 'OCT'
    summary = _cov_summary('OCT')

    @classmethod
    def cases(cls, plan):
        rows = _cov_plan_rows(plan, ('OCT',))
        rows.append(_cov_alloc_row('OCT', SYN / 'S2_-18.wav', {'pitchSecOn': 1, 'octOn': 1, 'octDry': 50, 'oct1': 50, 'oct2': 50}))
        return rows

    @staticmethod
    def measure(path, row, inp, ref):
        l, r = A.decode(path)
        m = {'kind': 'plan', 'basic': _cov_basic(l, r)}
        if m['basic']['nonfinite'] or Path(row['input']).stem != 'S2_-18':
            return m
        m['voices'] = {hz: [A.db(A.amplitude(l, hz * f, 1 + i * 2 + .3, 1 + i * 2 + 1.3)) for f in (1, .5, .25)] for i, hz in enumerate(OCT_HZ)}
        act = [k for k in (13, 14, 15) if row['params'].get(k, 0) > 0]
        if len(act) == 1:
            fac = {13: .5, 14: .25, 15: 1.0}[act[0]]
            st = {hz: s for s, _, hz, _ in _cov_segments('S2_-18')}
            m['onsets'] = {hz: _oct_onset_ms(l, st[hz], hz * fac) for hz in OCT_ALIGN_HZ if hz in st}
        return m

    @staticmethod
    def compare_kind(ref, cand, tol):
        rows = []
        if 'voices' not in ref or 'voices' not in cand:
            return rows
        p = ref['row']['params']
        lv = {k: p.get(k, 0) for k in (13, 14, 15)}
        col = {'direct': 0, 'oct1': 1, 'oct2': 2}
        if all(v == 0 for v in lv.values()):
            mx = max(max(v) for v in cand['voices'].values())
            rows.append(_cov_row('all voices', 'silence_dbfs', max(max(v) for v in ref['voices'].values()), mx, tol))
            return rows
        k = next(k for k, v in lv.items() if v > 0)
        voice, c = OCT_VOICE[k], col[OCT_VOICE[k]]
        law = {}
        for hz in OCT_HZ:
            a, b = ref['voices'][hz][c], cand['voices'][hz][c]
            rows.append(_cov_row(f'{voice} {hz:g} Hz', 'voice_level_db', a, b, tol, info=hz < 82))
            law[hz] = (a, b)
            other = [cand['voices'][hz][j] for j in range(3) if j != c]
            ref_other = [ref['voices'][hz][j] for j in range(3) if j != c]
            rows.append(_cov_row(f'{voice} {hz:g} Hz', 'leak_dbfs', max(ref_other), max(other), tol, info=True))
        rows[-1]['detail'] = {'voice': voice, 'level': lv[k], 'law': law, 'on_ref': ref.get('onsets'), 'on_cand': cand.get('onsets')}
        return rows

    @staticmethod
    def aggregate(rows, tol):
        out = []
        det = [r['detail'] for r in rows if 'detail' in r and 'law' in r['detail']]
        for voice in ('oct1', 'oct2', 'direct'):
            full = next((d for d in det if d['voice'] == voice and d['level'] == 1.0), None)
            if not full:
                continue
            for lv in (0.25, 0.5, 0.75):
                d = next((d for d in det if d['voice'] == voice and d['level'] == lv), None)
                if not d:
                    continue
                hz = [h for h in OCT_HZ if h >= 82]
                ra = statistics.median(d['law'][h][0] - full['law'][h][0] for h in hz)
                ca = statistics.median(d['law'][h][1] - full['law'][h][1] for h in hz)
                out.append(_cov_row(f'{voice} {lv:g} vs 1', 'oct_law_db', ra, ca, tol))
        # Alignment: onset of Oct1/Oct2 (100 %) relative to Direct (100 %), median over 220–3520 Hz inputs
        full = {d['voice']: d for d in det if d['level'] == 1.0 and d.get('on_cand')}
        if 'direct' in full:
            for v in ('oct1', 'oct2'):
                if v not in full:
                    continue
                lag = lambda key: statistics.median(full[v][key][h] - full['direct'][key][h] for h in OCT_ALIGN_HZ  # noqa: E731
                                                    if not math.isnan(full[v][key][h]) and not math.isnan(full['direct'][key][h]))
                out.append(_cov_row(f'{v} vs direct', 'voice_align_ms', lag('on_ref'), lag('on_cand'), tol))
        return _cov_failed(rows, out)


# ------------------------------------------------ Amp / Cab
AMP_KNOBS = {  # stage3 knob index -> (channel, our id, band of analyze_s2)
    37: (0, 'ampBass', 82), 38: (0, 'ampMid', 880), 39: (0, 'ampTreble', 3520),
    42: (1, 'ampBass', 82), 43: (1, 'ampMid', 880), 44: (1, 'ampTreble', 3520), 46: (1, 'ampPresence', 3520), 47: (1, 'ampDepth', 82),
    50: (2, 'ampBass', 82), 51: (2, 'ampMid', 880), 52: (2, 'ampTreble', 3520), 54: (2, 'ampPresence', 3520), 55: (2, 'ampDepth', 82),
}
CAB_AMPS = ('cln', 'rst', 'hot')


class AmpCabBlock(CovBlock):
    """NamAmpEngine (built-in) + DualCabIR: knob/gain direction, Cab Position/Distance direction, IR length; timbre info; NaN, peak, alloc."""
    name = 'AmpCab'
    summary = _cov_summary('AmpCab')

    @classmethod
    def cases(cls, plan):
        rows = _cov_plan_rows(plan, ('Amp', 'Amp/Cab', 'Cab'))
        fixed = _cov_fixed()
        s3 = {r['case']: r for r in read_csv(RUN / 'metrics/amp-stage3-summary.csv')}
        for idx, (ch, our, band) in AMP_KNOBS.items():
            for v in ('0', '1'):
                case = f"s3_{CAB_AMPS[ch]}_knob{idx}_{v}"
                if case not in s3:
                    continue
                o = dict(fixed, ampSecOn=1, ampChannel=ch, ampGain=5, ampBass=5, ampMid=5, ampTreble=5, ampPresence=5, ampDepth=5, ampMaster=5)
                o[our] = 10 * float(v)
                rows.append({'case': case, 'block': 'AmpCab', 'input': str(SYN / 'S2_-18.wav'), 'group': 'KNOB', 'mode': 'Mono', 'params': {},
                             'ref': None, 'ours_override': o,
                             'cov': {'kind': 'knob', 'idx': idx, 'value': float(v), 'band': band,
                                     'ref_band_db': float(s3[case][f'rms_{band}hz_db'])}})
        pos = {(r['amp'], float(r['position']), float(r['distance'])): r for r in read_csv(RUN / 'metrics/positions.csv')}
        for k, amp in enumerate(CAB_AMPS):
            for p in (0.0, 0.5, 1.0):
                for d in (0.0, 1.0):
                    ref = pos[(amp, p, d)]
                    o = dict(fixed, cabSecOn=1, ampCabLink=0, cabAOn=1, cabBOn=0, cabAMicPos=p, cabAMicDist=d, cabAHpf=20, cabALpf=20000,
                             cabALevel=0, cabAPan=0, cabAPhase=0, cabADelay=0, _extra_args=['--cab-preset', f'A={k}'])
                    rows.append({'case': f'cab_pos{p:g}_dist{d:g}_{amp}', 'block': 'AmpCab', 'input': str(SYN / 'S1.wav'), 'group': 'POS',
                                 'mode': 'Mono', 'params': {}, 'ref': None, 'ours_override': o,
                                 'cov': {'kind': 'pos', 'amp': amp, 'pos': p, 'dist': d, 'ref_centroid': float(ref['centroid_hz']),
                                         'ref_ir_ms': float(ref['ir_ms_to_-60dB']), 'ref_gain_db': float(ref['gain_db'])}})
        rows.append(_cov_alloc_row('AmpCab', SYN / 'S3.wav', {'ampSecOn': 1, 'ampChannel': 2, 'ampGain': 10, 'cabSecOn': 1, 'cabAOn': 1, 'cabBOn': 1}))
        return rows

    @staticmethod
    def ref_from_csv(row):
        cov = row['cov']
        if cov['kind'] == 'knob':
            return {'kind': 'knob', 'band_db': cov['ref_band_db']}
        return {'kind': 'pos', 'centroid': cov['ref_centroid'], 'ir_ms': cov['ref_ir_ms'], 'gain_db': cov['ref_gain_db']}

    @staticmethod
    def measure(path, row, inp, ref):
        l, r = A.decode(path)
        kind, stem = row['cov']['kind'], Path(row['input']).stem
        m = {'kind': kind, 'basic': _cov_basic(l, r), 'stem': stem}
        if m['basic']['nonfinite']:
            return m
        if kind == 'knob':
            AS = amp_lib()
            _, band, _, _ = AS.analyze_s2(SR, list(l), AS.load_segments()['S2_-18'])
            m['band_db'] = band[row['cov']['band']]
        elif stem == 'S1':
            a = mics_lib()['analyse'](Path(path))
            m.update({'centroid': a['centroid_hz'], 'ir_ms': a['ir_ms'], 'gain_db': a['gain_db']})
        elif stem == 'S3':
            AS = amp_lib()
            _, band, h220, _, comp = AS.analyze_s3(SR, list(l), AS.load_segments()['S3'])
            m.update({'rms_220': band.get(220), 'thd_220': h220['thd_220_db'] if h220 else None, 'comp': comp if comp != '' else None})
            if row['case'] == 'amp_1_gain_0.5':
                # Central half-second of the quiet RST tones, free of switching transients.
                windows = {lvl: (st + en) / (2 * SR) for st, en, hz, lvl in _cov_segments('S3') if hz == 55}
                m['rst_quiet'] = {
                    lvl: A.db(A.amplitude(l, 55, windows[lvl] - .25, windows[lvl] + .25) / math.sqrt(2))
                    for lvl in (-48, -36)
                }
        return m

    @classmethod
    def compare_kind(cls, ref, cand, tol):
        rows = []
        cov = ref['row']['cov']
        if ref['kind'] == 'knob':
            rows.append(_cov_row(f"band {cov['band']} Hz", 'knob_band_db', ref['band_db'], cand.get('band_db'), tol, info=True))
            rows[-1]['detail'] = {'kind': 'knob', 'cov': cov, 'ref': ref['band_db'], 'cand': cand.get('band_db')}
        elif ref['kind'] == 'pos' or 'centroid' in ref:
            rows.append(_cov_row('centroid', 'centroid_hz', ref['centroid'], cand.get('centroid'), tol, info=True))
            rows.append(_cov_row('IR −60 dB', 'ir_ms', ref['ir_ms'], cand.get('ir_ms'), tol))
            rows.append(_cov_row('gain', 'cab_gain_db', ref['gain_db'], cand.get('gain_db'), tol, info=True))
            if ref['kind'] == 'pos':
                rows[-1]['detail'] = {'kind': 'pos', 'cov': cov, 'cand': cand.get('centroid')}
        elif 'rms_220' in ref and cand.get('rms_220') is not None:
            for lvl, db in ref.get('rst_quiet', {}).items():
                rows.append(_cov_row(f'55 Hz {lvl} dBFS', 'rst_quiet_55_db', db, cand['rst_quiet'][lvl], tol))
            rows.append(_cov_row('220 Hz −18', 'rms_220_db', ref['rms_220'], cand['rms_220'], tol, info=True))
            if ref.get('thd_220') is not None and cand.get('thd_220') is not None:
                rows.append(_cov_row('220 Hz −18', 'thd_220_db', ref['thd_220'], cand['thd_220'], tol, info=True))
            if ref.get('comp') is not None and cand.get('comp') is not None:
                rows.append(_cov_row('220 Hz −36→−6', 'compression_db', ref['comp'], cand['comp'], tol, info=True))
            m = re.match(r'amp_(\d)_gain_([\d.]+)$', ref['case'])
            if m and ref.get('thd_220') is not None and cand.get('thd_220') is not None:
                rows[-1]['detail'] = {'kind': 'gain', 'ch': int(m.group(1)), 'gain': float(m.group(2)), 'ref': ref['thd_220'], 'cand': cand['thd_220']}
        return rows

    @staticmethod
    def aggregate(rows, tol):
        out = []
        det = [r['detail'] for r in rows if 'detail' in r]

        def direction(point, metric, rr, cc, min_ref=2.0):
            out.append(_cov_direction(point, metric, rr, cc, tol, min_ref))
        # Knob direction: band(knob=1) − band(knob=0)
        for idx, (ch, our, band) in AMP_KNOBS.items():
            k = {d['cov']['value']: d for d in det if d['kind'] == 'knob' and d['cov']['idx'] == idx}
            if 0.0 in k and 1.0 in k and k[0.0]['cand'] is not None and k[1.0]['cand'] is not None:
                direction(f"{CAB_AMPS[ch]} {our} @{band} Hz", 'knob_direction_db', k[1.0]['ref'] - k[0.0]['ref'], k[1.0]['cand'] - k[0.0]['cand'])
        # Gain direction: THD(220 Hz, −18 dBFS) at gain 1 minus at gain 0.25
        for ch in (0, 1, 2):
            g = {d['gain']: d for d in det if d['kind'] == 'gain' and d['ch'] == ch}
            if 0.25 in g and 1.0 in g:
                direction(f'{CAB_AMPS[ch]} gain 0.25→1', 'gain_thd_direction_db', g[1.0]['ref'] - g[0.25]['ref'], g[1.0]['cand'] - g[0.25]['cand'])
        # Cab: Position ↑ → darker, Distance ↑ → brighter (centroid)
        pos = {(d['cov']['amp'], d['cov']['pos'], d['cov']['dist']): d for d in det if d['kind'] == 'pos'}
        for amp in CAB_AMPS:
            for dist in (0.0, 1.0):
                a, b = pos.get((amp, 0.0, dist)), pos.get((amp, 1.0, dist))
                if a and b and a['cand'] and b['cand']:
                    direction(f'{amp} dist {dist:g}: pos 0→1', 'cab_pos_direction_hz', b['cov']['ref_centroid'] - a['cov']['ref_centroid'],
                              b['cand'] - a['cand'], min_ref=100.0)
            for p in (0.0, 0.5, 1.0):
                a, b = pos.get((amp, p, 0.0)), pos.get((amp, p, 1.0))
                if a and b and a['cand'] and b['cand']:
                    direction(f'{amp} pos {p:g}: dist 0→1', 'cab_dist_direction_hz', b['cov']['ref_centroid'] - a['cov']['ref_centroid'],
                              b['cand'] - a['cand'], min_ref=100.0)
        return _cov_failed(rows, out)


# ------------------------------------------------ WOW automation curves (20.12.2026, ../fixes/regress-coverage-2.md)
# Reference: auto_wow_{mode}_{0.1|0.5|2|8} (heel→toe→heel sweeps on S9_24, 220 Hz) and auto_wow_holds_{mode} (S9_20, held
# steps 0/25/50/75/100/0 %); envelope from plan.csv `automation` (REAPER shapes: 0 linear, 1 square). The candidate gets the
# same envelope via `buzzrig_render --automate-env` (value set once per 512-sample block, as host automation).
_WA_N, _WA_L, _WA_HOP = 8192, 4096, 960
_WA_WIN = [.5 - .5 * math.cos(2 * math.pi * i / (_WA_L - 1)) for i in range(_WA_L)]


def _wa_track(l):
    """Pitch/level trajectory exactly as v2/analyze_extra.py (metrics/automation.csv): Hann 4096, FFT 8192, hop 20 ms,
    parabolic (log) peak; -> [(t_center_s, semitones re 220 Hz, rms dBFS)]; windows with rms < 1e-7 skipped."""
    out = []
    for i in range(0, len(l) - _WA_L, _WA_HOP):
        x = l[i:i + _WA_L]
        rms = A.rms(x)
        if rms < 1e-7:
            continue
        z = A.fft([v * w for v, w in zip(x, _WA_WIN)] + [0.] * (_WA_N - _WA_L))
        p = [abs(v) ** 2 for v in z[:_WA_N // 2]]
        k = max(range(2, len(p) - 1), key=p.__getitem__)
        v = [math.log(max(p[j], 1e-30)) for j in (k - 1, k, k + 1)]
        den = v[0] - 2 * v[1] + v[2]
        off = .5 * (v[0] - v[2]) / den if den else 0
        hz = (k + max(-.5, min(.5, off))) * SR / _WA_N
        out.append(((i + _WA_L / 2) / SR, 12 * math.log2(hz / 220), A.db(rms)))
    return out


def _wa_env_arg(automation, scale=100.0):
    """plan.csv automation '9|t,v,shape;...' (v normalized) -> 'wowPedal=t:v%:hold,...' for --automate-env."""
    env = automation.split('|', 1)[1]
    pts = []
    for p in env.split(';'):
        t, v, s = p.split(',')
        pts.append(f'{float(t):g}:{float(v) * scale:g}:{1 if int(float(s)) == 1 else 0}')
    return 'wowPedal=' + ','.join(pts)


def _wa_stats(ref, cand):
    """Steady windows (ref level ≥ median − 1.5 dB) paired by time; static = ref flat (±2 c over ±3 windows), motion = ref
    moving. -> dict of the block metrics (cents, ms, dB)."""
    cd = {round(t * 1000): (s, d) for t, s, d in cand}
    med = statistics.median(d for _, _, d in ref)
    pr = [(t, s, cd[round(t * 1000)][0], d, cd[round(t * 1000)][1]) for t, s, d in ref if round(t * 1000) in cd and d > med - 1.5]
    if len(pr) < 10:
        return None
    ts, rs, cs = [p[0] for p in pr], [p[1] for p in pr], [p[2] for p in pr]
    n = len(pr)
    sl = [0.0] * n
    for k in range(1, n - 1):
        if ts[k + 1] - ts[k - 1] < 0.05:
            sl[k] = (rs[k + 1] - rs[k - 1]) / (ts[k + 1] - ts[k - 1])
    mov = {k for k in range(1, n - 1) if abs(sl[k]) > 0.5 or abs(rs[k + 1] - rs[k - 1]) > 0.05}
    stat = [k for k in range(n) if k not in mov and all(abs(rs[j] - rs[k]) < 0.02 for j in range(max(0, k - 3), min(n, k + 4)))]
    es = sorted(abs(cs[k] - rs[k]) * 100 for k in stat)
    em = sorted(abs(cs[k] - rs[k]) * 100 for k in mov)
    pct = lambda v, q: v[min(len(v) - 1, int(q * len(v)))] if v else float('nan')  # noqa: E731
    den = sum(sl[k] ** 2 for k in mov)
    # least squares c(t) ≈ r(t − lag) ≈ r(t) − lag·r'(t) over the motion windows; > 0: candidate later
    lag = -1000 * sum((cs[k] - rs[k]) * sl[k] for k in mov) / den if den else float('nan')
    lr, lc = [p[3] for p in pr], [p[4] for p in pr]
    return {'static_med': pct(es, .5), 'static_p95': pct(es, .95), 'motion_med': pct(em, .5), 'motion_p95': pct(em, .95),
            'lag_ms': lag, 'level_delta': statistics.median(c - r for r, c in zip(lr, lc)),
            'span_ref': max(lr) - min(lr), 'span_cand': max(lc) - min(lc), 'n_static': len(es), 'n_motion': len(em)}


class WOWAutoBlock(CovBlock):
    """WOW pedal automation (PLAN этап 5): pitch trajectory and level along heel↔toe sweeps and held steps vs the reference
    renders of the same envelope. Reference Fatso (−12…+12) ↔ our Fatso (−12…0) is info; 0.1 s sweep motion error is info
    (85 ms analysis window ≈ sweep length)."""
    name = 'WOWAuto'
    summary = _cov_summary('WOWAuto')

    @classmethod
    def cases(cls, plan):
        rows = [r for r in _cov_plan_rows(plan, ('WOW',)) if r['case'].startswith('auto_wow_') and r.get('automation', '').startswith('9|')]
        for r in rows:
            r['ours_override']['_extra_args'] = ['--automate-env', _wa_env_arg(r['automation'])]
            r['cov']['ref_mode'] = int(round(r['params'].get(11, 0) * 2))
            r['cov']['fast'] = r['case'].endswith('_0.1')
        return rows

    @staticmethod
    def measure(path, row, inp, ref):
        l, r = A.decode(path)
        m = {'kind': 'plan', 'basic': _cov_basic(l, r)}
        if not m['basic']['nonfinite']:
            m['curve'] = _wa_track(l)
        return m

    @staticmethod
    def compare_kind(ref, cand, tol):
        if 'curve' not in ref or 'curve' not in cand:
            return []
        st = _wa_stats(ref['curve'], cand['curve'])
        if st is None:
            return [_cov_row('curve', 'static_med_cents', 0.0, float('nan'), tol)]
        cov = ref['row']['cov']
        info = cov['ref_mode'] == 0     # reference Fatso −12…+12 vs ours −12…0
        rows = [_cov_row(f"static ({st['n_static']} окон)", 'static_med_cents', 0.0, st['static_med'], tol, info=info),
                _cov_row('static', 'static_p95_cents', 0.0, st['static_p95'], tol, info=info),
                _cov_row(f"motion ({st['n_motion']} окон)", 'motion_med_cents', 0.0, st['motion_med'], tol, info=info or cov['fast']),
                _cov_row('motion', 'motion_p95_cents', 0.0, st['motion_p95'], tol, info=True),
                _cov_row('motion', 'lag_ms', 0.0, st['lag_ms'], tol, info=info),
                _cov_row('steady', 'auto_level_delta_db', 0.0, st['level_delta'], tol, info=info),
                _cov_row('steady', 'level_span_db', st['span_ref'], st['span_cand'], tol, info=info)]
        return rows

    @staticmethod
    def aggregate(rows, tol):
        return _cov_failed(rows, [])


# ------------------------------------------------ OD / DRT on the S4 log sweep: aliasing, frequency response, DC (20.12.2026)
# S4_-18: log sweep 20 Hz → 20 kHz, −18 dBFS, samples 48000…624000 (12 s, 0,83 oct/s). STFT 2048 (Nuttall, sidelobes −93 dB),
# hop 1024; instantaneous f0 per frame from the dry input. Per frame: fundamental (k = 1), harmonics k·f0 (k ≥ 2, < Nyquist,
# half-width k·Δf/2 + 6 bins, Δf = sweep travel within the frame), DC (bins 0–6) and the rest = inharmonic (aliases folded from
# above Nyquist + noise), counted 20 Hz…18 kHz. Analysis floor on the dry input: −91…−93 dBc.
_S4_N, _S4_HOP, _S4_A, _S4_B = 2048, 1024, 48000, 624000
_S4_WIN = [0.355768 - 0.487396 * math.cos(2 * math.pi * i / (_S4_N - 1)) + 0.144232 * math.cos(4 * math.pi * i / (_S4_N - 1))
           - 0.012604 * math.cos(6 * math.pi * i / (_S4_N - 1)) for i in range(_S4_N)]
_S4_BANDS = ((500, 1000), (1000, 2000), (2000, 4000), (4000, 8000), (8000, 12000))
_S4_FLOOR = -85.0
_S4_IN = None


def _s4_power(x):
    out = []
    for i in range(_S4_A, min(len(x), _S4_B) - _S4_N, _S4_HOP):
        z = A.fft([v * w for v, w in zip(x[i:i + _S4_N], _S4_WIN)])
        out.append([abs(v) ** 2 for v in z[:_S4_N // 2 + 1]])
    return out


def _s4_split(P, F):
    """-> [(f0, E_fund, E_harm, E_inharm, E_dc)] per frame with 30 Hz ≤ f0 ≤ 12 kHz."""
    df = SR / _S4_N
    rate = math.log2(1000) / 12
    rows = []
    for p, f in zip(P, F):
        if f < 30 or f > 12000:
            continue
        spread = f * (2 ** (rate * _S4_N / SR) - 1)
        mask = [0] * len(p)
        k = 1
        while k * f < SR / 2 - df:
            lo = int(max(0, (k * f - k * spread / 2) / df - 6))
            hi = int(min(len(p) - 1, (k * f + k * spread / 2) / df + 6))
            for b in range(lo, hi + 1):
                if not mask[b]:
                    mask[b] = k
            k += 1
        for b in range(0, 7):
            if not mask[b]:
                mask[b] = -1
        top = int(18000 / df)
        rows.append((f, sum(p[b] for b in range(len(p)) if mask[b] == 1), sum(p[b] for b in range(len(p)) if mask[b] >= 2),
                     sum(p[b] for b in range(1, top) if mask[b] == 0), sum(p[b] for b in range(0, 7))))
    return rows


def _s4_input():
    """(f0 per frame, split of the dry input) — cached per process."""
    global _S4_IN
    if _S4_IN is None:
        P = _s4_power(A.decode(str(SYN / 'S4_-18.wav'))[0])
        F = []
        for p in P:
            k = max(range(2, len(p) - 1), key=p.__getitem__)
            v = [math.log(max(p[j], 1e-30)) for j in (k - 1, k, k + 1)]
            den = v[0] - 2 * v[1] + v[2]
            F.append((k + (.5 * (v[0] - v[2]) / den if den else 0)) * SR / _S4_N)
        _S4_IN = (F, _s4_split(P, F))
    return _S4_IN


class S4DriveBlock(CovBlock):
    """OD/DRT on S4 (log sweep −18 dBFS, Drive/Dist 0/0.5/1): inharmonic (alias) level per f0 band, DC offset — active;
    fundamental response 65 Hz–8 kHz (tone, character) vs reference — info (PLAN этап 4 criterion 0,5 dB RMS listed)."""
    name = 'S4Drive'
    summary = _cov_summary('S4Drive')

    @classmethod
    def cases(cls, plan):
        return [r for r in _cov_plan_rows(plan, ('OD', 'DRT')) if Path(r['input']).stem.startswith('S4')]

    @staticmethod
    def measure(path, row, inp, ref):
        l, r = A.decode(path)
        m = {'kind': 'plan', 'basic': _cov_basic(l, r)}
        if m['basic']['nonfinite']:
            return m
        F, IN = _s4_input()
        rows = _s4_split(_s4_power(l), F)
        m['alias'] = {}
        for lo, hi in _S4_BANDS:
            v = [10 * math.log10(max(ei, 1e-30) / max(ef, 1e-30)) for (f, ef, _, ei, _) in rows if lo <= f < hi]
            m['alias'][(lo, hi)] = statistics.median(v) if v else float('nan')
        # fundamental response re the dry input, 1/6-oct bins 65 Hz…8 kHz (median per bin)
        bins = {}
        for (f, ef, *_), ie in zip(rows, IN):
            if 65 <= f <= 8000 and ef > 0 and ie[1] > 0:
                bins.setdefault(round(6 * math.log2(f / 65)), []).append(10 * math.log10(ef / ie[1]))
        m['fr'] = {b: statistics.median(v) for b, v in bins.items()}
        seg = l[_S4_A:_S4_B]
        mean, rms = sum(seg) / len(seg), A.rms(seg)
        m['dc_dbc'] = A.db(abs(mean) / rms) if rms > 0 else float('nan')
        return m

    @staticmethod
    def compare_kind(ref, cand, tol):
        if 'alias' not in ref or 'alias' not in cand:
            return []
        rows = []
        for (lo, hi), a in ref['alias'].items():
            c = cand['alias'].get((lo, hi), float('nan'))
            ra, ca = max(a, _S4_FLOOR), max(c, _S4_FLOOR) if not math.isnan(c) else c
            t = _cov_tol(tol, 'alias_dbc')
            ok = (not math.isnan(ca)) and ca - ra <= float(t['limit'])
            rows.append(_cov_row(f'f0 {lo / 1000:g}–{hi / 1000:g} кГц', 'alias_dbc', a, c, tol, delta=ca - ra, ok=ok, info=lo >= 8000))
        d = [cand['fr'][b] - ref['fr'][b] for b in sorted(ref['fr']) if b in cand['fr']]
        if d:
            off = statistics.median(d)
            rows.append(_cov_row('65 Гц–8 кГц', 'fr_offset_db', 0.0, off, tol))
            rows.append(_cov_row('65 Гц–8 кГц', 'fr_rms_db', 0.0, math.sqrt(sum((x - off) ** 2 for x in d) / len(d)), tol))
            rows.append(_cov_row('65 Гц–8 кГц', 'fr_max_db', 0.0, max(abs(x - off) for x in d), tol))
        rows.append(_cov_row('S4 12 с', 'dc_offset_dbc', ref['dc_dbc'], cand['dc_dbc'], tol))
        return rows

    @staticmethod
    def aggregate(rows, tol):
        return _cov_failed(rows, [])


BLOCKS = {
    'Transpose': TransposeBlock(),
    'TransposeDI': TransposeDIBlock(),
    'TransposeTrem': TransposeTremBlock(),
    'Doubler': DoublerBlock(),
    'Gate': GateBlock(),
    'EQ': EQBlock(),
    'Delay': DelayBlock(),
    'Reverb': ReverbBlock(),
    'OD': ODBlock(),
    'DRT': DRTBlock(),
    'PHSR': PHSRBlock(),
    'CHR': CHRBlock(),
    'WOW': WOWBlock(),
    'OCT': OCTBlock(),
    'AmpCab': AmpCabBlock(),
    'WOWAuto': WOWAutoBlock(),
    'S4Drive': S4DriveBlock(),
}


# ---------------------------------------------------------------- jobs (run in worker processes)
def job_ref(block_name, case, inp, ours, ctx=None):
    blk = BLOCKS[block_name]
    if getattr(blk, 'wants_ref_ctx', False):
        return case, blk.ref_metrics(case, inp, ours, ctx=ctx)
    return case, blk.ref_metrics(case, inp, ours)


def job_cand(backend_name, args_dict, block_name, case, inp_float, inp_orig, ours, variant, out, ctx=None):
    be = BACKENDS[backend_name](argparse.Namespace(**args_dict))
    blk = BLOCKS[block_name]
    cmd = be.render(getattr(blk, 'plan_block', block_name), inp_float, out, ours, variant)
    if getattr(blk, 'wants_ctx', False):
        return case, variant, cmd, blk.cand_metrics(out, inp_orig, ours, ctx=ctx)
    return case, variant, cmd, blk.cand_metrics(out, inp_orig, ours)


# ---------------------------------------------------------------- report
def fmt(v):
    if v is None or v == '':
        return ''
    if isinstance(v, bool):
        return 'pass' if v else 'FAIL'
    if isinstance(v, float):
        return '' if math.isnan(v) else f'{v:.4f}'
    return str(v)


def f2(v):
    return '—' if v is None or (isinstance(v, float) and math.isnan(v)) else f'{v:.2f}'


def write_summary(path, meta, results, notes, block=None):
    L = [f"# Регрессия {meta['block']} — {meta['label']}", '',
         f"Запуск {meta['timestamp']}, backend `{meta['backend']}`, бинарник `{meta['binary']}` (SHA-256 `{meta['binary_sha256'][:16]}…`).",
         f"Кейсов: {meta['n_cases']} ({meta['cases_regex']}), варианты: {', '.join(meta['variants'])}. Эталон: `{RUN.relative_to(G)}/raw/reference`.", '']
    groups = {}
    for r in results:
        groups.setdefault((r['mode'], str(r['formant']), str(r['chug'])), []).append(r)
    L += ['## Сводка по группам', '',
          '| Режим | Formant | Chug | мед. \\|ΔRMS\\| 82–3520, dB | макс. \\|ΔRMS\\| 82–3520 | макс. \\|ΔRMS\\| все | макс. \\|cent\\| все (эталон) | макс. \\|cent\\| 41–73 (эталон) | мед. Δresidual, dB | Итог |',
          '|---|---:|---:|---:|---:|---:|---:|---:|---:|---|']
    if block is not None and hasattr(block, 'summary'):
        L = L[:-4]
        L += ['## Агрегаты по группам', '', '| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |', '|---|---|---:|---:|---:|---|---|']
        for r in results:
            if r['case'] == '*':
                L.append(f"| {r['mode']} | {r['metric']} | {f2(r['reference'])} | {f2(r['candidate'])} | {f2(r['delta'])} | {r['tolerance']} | {fmt(r['pass'])} |")
        L += [''] + block.summary(results)
        groups = {}
    for (mode, fo, ch), rows in groups.items():
        agg = {r['metric']: r for r in rows if r['case'] == '*'}
        if not agg:
            continue
        g = lambda m, k='candidate': agg[m][k] if m in agg else None  # noqa: E731
        verdict = 'PASS' if all(r['pass'] is True for r in agg.values() if r['pass'] != '') else 'FAIL'
        L.append(f"| {mode} | {fo} | {ch} | {f2(g('rms_abs_delta_median'))} | {f2(g('rms_abs_delta_max'))} | {f2(g('rms_abs_delta_max_all'))} | "
                 f"{f2(g('pitch_abs_cents_max'))} ({f2(g('pitch_abs_cents_max', 'reference'))}) | {f2(g('pitch_abs_cents_max_low'))} ({f2(g('pitch_abs_cents_max_low', 'reference'))}) | "
                 f"{f2(g('residual_delta_median', 'delta'))} | {verdict} |")
    fails = [r for r in results if r['case'] != '*' and r['pass'] is False]
    L += ['', f'## Непройденные точки ({len(fails)})', '']
    if fails:
        L += ['| Кейс | Режим | Formant | Точка | Метрика | Эталон | Кандидат | Δ | Допуск |', '|---|---|---:|---|---|---:|---:|---:|---|']
        for r in sorted(fails, key=lambda r: (r['metric'], r['mode'], -abs(r['delta'] or 0))):
            L.append(f"| {r['case']} | {r['mode']} | {r['formant']} | {r['point']} | {r['metric']} | {f2(r['reference'])} | {f2(r['candidate'])} | {f2(r['delta'])} | {r['tolerance']} |")
    else:
        L.append('Нет.')
    if notes:
        L += ['', '## Замечания', ''] + [f'- {n}' for n in notes]
    L += ['', 'Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.']
    path.write_text('\n'.join(L) + '\n')


def params_str(ours):
    fixed = {m['our_id'] for m in load_mapping() if m['ref_scale'] == 'fixed'} - {'chug'}
    return ';'.join(f'{k}={v:g}' if isinstance(v, (int, float)) else f'{k}={v}' for k, v in sorted(ours.items()) if k not in fixed and not k.startswith('_'))


# ---------------------------------------------------------------- main
def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--block', default='Transpose', choices=sorted(BLOCKS))
    ap.add_argument('--backend', default='pitch', choices=sorted(BACKENDS))
    ap.add_argument('--cases', help='regex по имени кейса из plan.csv (по умолчанию — свой для блока)')
    ap.add_argument('--modes', default='tight,balanced,ultra', help='pitch backend: режимы качества через запятую')
    ap.add_argument('--formant', default='65', help='pitch backend: formant %% через запятую')
    ap.add_argument('--chug', default='0')
    ap.add_argument('--mix', default='100')
    ap.add_argument('--set', action='append', help='plugin backend: доп. --set id=value')
    ap.add_argument('--tail-sec', default='0', help='plugin backend: хвост после входа')
    ap.add_argument('--block-size', default='512', help='plugin backend: размер блока process()')
    ap.add_argument('--label', default='run')
    ap.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) - 2))
    ap.add_argument('--scratch', default=os.environ.get('REGRESS_SCRATCH', str(Path(tempfile.gettempdir()) / 'gojira-regress')),
                    help='куда класть WAV кандидата (не в проект)')
    ap.add_argument('--splice-bin', help='splice backend: путь к splice_cli (иначе $SPLICE_CLI или build/splice_cli)')
    ap.add_argument('--splice-args', default='', help="splice backend: наборы опций движка через ';', напр. 'jmax=25;jmax=15 bias=0.1'")
    ap.add_argument('--keep-audio', action='store_true', help='скопировать WAV кандидата в папку прогона')
    ap.add_argument('--no-build', action='store_true', help='не пересобирать бинарник перед запуском')
    args = ap.parse_args()

    block = BLOCKS[args.block]
    backend = BACKENDS[args.backend](args)
    ts = datetime.datetime.now().strftime('%Y%m%d-%H%M%S')
    run_dir = HERE / 'runs' / f'{ts}-{args.label}'
    scratch = Path(args.scratch) / f'{ts}-{args.label}'

    if not args.no_build:
        target = backend.binary.name
        r = subprocess.run(['cmake', '--build', str(ROOT / 'build'), '--target', target], capture_output=True, text=True)
        if r.returncode != 0:
            print(f'сборка {target} не удалась:\n{r.stdout[-2000:]}{r.stderr[-2000:]}', file=sys.stderr)
    ok, why = backend.available()
    if not ok:
        print(f'SKIP: {why}')
        return 0

    plan = load_plan()
    rx = re.compile(args.cases or block.default_cases)
    if hasattr(block, 'cases'):
        n_params = len(inspect.signature(block.cases).parameters)
        pool = block.cases(plan, scratch) if n_params >= 2 else block.cases(plan)
    else:
        pool = [r for r in plan if r['block'] == args.block]
    rows = [r for r in pool if rx.search(r['case']) and block.applicable(r)
            and (('ref' in r and r['ref'] is None) or Path(r.get('ref') or RUN / 'raw/reference' / f"{r['case']}.wav").exists())]
    if not rows:
        print('нет подходящих кейсов')
        return 1
    settings = load_settings({r['case'] for r in rows})
    mapping = load_mapping()
    tol = load_tolerances(args.block)
    notes = []
    scratch.mkdir(parents=True, exist_ok=True)
    float_inputs, ours_by_case = {}, {}
    for r in rows:
        if 'ours_override' in r:
            ours, n = dict(r['ours_override']), []
        else:
            ours, n = map_case(r, settings, mapping)
        ours_by_case[r['case']] = ours
        notes += [f"{r['case']}: {x}" for x in n]
        fmtd = settings.get(r['case'], {}).get(4, (None, ''))[1]
        if args.block in ('Transpose', 'TransposeDI') and fmtd and float(fmtd.split()[0]) != ours.get('transpose'):
            notes.append(f"{r['case']}: mapping дал {ours.get('transpose')} st, эталон показывает «{fmtd}»")
        src = Path(r['input'])
        if src not in float_inputs:
            if r.get('native_sr'):
                float_inputs[src] = src
            else:
                float_inputs[src] = to_float_wav(src, Path(args.scratch) / f"in-{hashlib.sha256(str(src).encode()).hexdigest()[:16]}-u.wav")

    variants = backend.variants()
    args_dict = vars(args)
    os.environ['REGRESS_SCRATCH'] = str(Path(args.scratch))
    if args.block == 'TransposeDI':
        di_lib()  # compile the C helper once before the workers start
    elif args.block == 'Doubler':
        dbl_lib()
    elif args.block == 'Reverb':
        rev_lib()
    if hasattr(block, 'prepare'):
        block.prepare()  # compile native helpers once before the workers start
    with ProcessPoolExecutor(args.jobs) as ex:
        ref_f = [ex.submit(job_ref, args.block, r['case'], r['input'], ours_by_case[r['case']],
                           {'case': r['case'], 'ref': r.get('ref'), 'row': r}) for r in rows]
        cand_f = []
        for r in rows:
            for v in variants:
                out = scratch / f"{r['case']}_{v['mode']}_f{v['formant']}_c{v['chug']}.wav"
                cand_f.append(ex.submit(job_cand, args.backend, args_dict, args.block, r['case'], float_inputs[Path(r['input'])],
                                        r['input'], ours_by_case[r['case']], v, out, {'case': r['case'], 'ref': r.get('ref'), 'row': r}))
        refs = dict(f.result() for f in ref_f)
        cands = []
        for f in cand_f:
            try:
                cands.append(f.result())
            except Exception as e:  # keep going, record failure
                notes.append(f'рендер/анализ не удался: {e}')
    results, cmds = [], []
    for case, v, cmd, cm in cands:
        cmds.append(' '.join(cmd))
        for x in block.compare(refs[case], cm, tol):
            results.append({'case': case, 'mode': v['mode'], 'formant': v['formant'], 'chug': v['chug'],
                            'params': params_str(ours_by_case[case]), **x})
    groups = {}
    for x in results:
        groups.setdefault((x['mode'], x['formant'], x['chug']), []).append(x)
    for (mode, fo, ch), g in groups.items():
        for x in block.aggregate(g, tol):
            results.append({'case': '*', 'mode': mode, 'formant': fo, 'chug': ch, 'params': '', **x})

    run_dir.mkdir(parents=True, exist_ok=True)
    with (run_dir / 'results.csv').open('w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['case', 'mode', 'formant', 'chug', 'params', 'point', 'metric', 'reference', 'candidate', 'delta', 'tolerance', 'pass'])
        for x in results:
            w.writerow([x['case'], x['mode'], x['formant'], x['chug'], x['params'], x['point'], x['metric'],
                        fmt(x['reference']), fmt(x['candidate']), fmt(x['delta']), x['tolerance'], fmt(x['pass'])])
    meta = {'block': args.block, 'label': args.label, 'timestamp': ts, 'backend': args.backend,
            'binary': str(backend.binary.relative_to(ROOT) if backend.binary.is_relative_to(ROOT) else backend.binary), 'binary_sha256': sha256(backend.binary),
            'n_cases': len(rows), 'cases_regex': rx.pattern,
            'variants': [f"{v['mode']}/f{v['formant']}/chug{v['chug']}" for v in variants],
            'scratch_audio': str(scratch), 'argv': sys.argv[1:], 'commands_sample': cmds[:3]}
    (run_dir / 'run.json').write_text(json.dumps(meta, ensure_ascii=False, indent=1))
    write_summary(run_dir / 'summary.md', meta, results, sorted(set(notes)), block)
    if hasattr(block, 'extra_outputs'):
        block.extra_outputs(run_dir, results)
    if args.keep_audio:
        shutil.copytree(scratch, run_dir / 'audio', dirs_exist_ok=True)
    print(f'готово: {run_dir}')
    print((run_dir / 'summary.md').read_text().split('## Непройденные')[0][:6000])
    return 0


if __name__ == '__main__':
    sys.exit(main())
