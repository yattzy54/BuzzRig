#!/usr/bin/env python3
"""09-live: разбор двойных атак TransposeDI по событиям.

usage: python3 -I analyze.py <regress_dir> <cand_wav_dir> <scratch> [<splice_trace_-12_A02.f32>]
  regress_dir — каталог с regress.py (зеркало docs/archive/regression, рядом должны лежать локальные эталоны);
  cand_wav_dir — папка с WAV кандидата прогона TransposeDI; scratch — тот же --scratch, что у regress.py;
  trace — задержка головки по отсчётам из `SPLICE_TRACE=... splice_cli <вход стерео float> out.wav -12 raw=1 block=512`.
Только чтение звука, ничего не меняет.
"""
import array, math, os, re, sys
from pathlib import Path

reg, wavs, scratch = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3]
sys.path.insert(0, str(reg))
sys.dont_write_bytecode = True
os.environ['REGRESS_SCRATCH'] = scratch
import regress as R  # noqa: E402

cases = {r['case']: r for r in R.di_cases(R.load_plan())}


def feats(case):
    r = cases[case]
    return (R.di_features(r['input']), R.di_features(r['ref']),
            R.di_features(wavs / f'{case}_plugin_f_c0.wav'))


def events(case, rise=3.0, tol=3, hi=40):
    """Как в di_compare, но с настраиваемыми порогами. Возвращает (список атак, минуты)."""
    fi, fr, fc = feats(case)
    d = R.di_compare(fi, fr, fc)  # нужны только времена атак, задержки и выбор огибающей
    key, out = d['env'], []
    for o in d['onsets']:
        t = o['t']
        sr = t + round(o['ref'] if o['ref'] is not None else d['lag_ref'])
        sc = t + round(o['cand'] if o['cand'] is not None else d['lag_cand'])
        ti = R.reattacks(fi[key], t, hi=hi, rise=rise)
        tr = R.reattacks(fr[key], sr, hi=hi, rise=rise)
        tc = R.reattacks(fc[key], sc, hi=hi, rise=rise)
        out.append({'t': t, 'sr': sr, 'sc': sc, 'ti': ti, 'tr': tr, 'tc': tc, 'key': key,
                    'er': [p for p in tr if all(abs(p - q) > tol for q in ti)],
                    'ec': [p for p in tc if all(abs(p - q) > tol for q in tr + ti)]})
    return out, d['minutes']


def poisson_ci(k, a=0.05):
    def cdf(lam, n):
        s = t = math.exp(-lam)
        for i in range(1, n + 1):
            t *= lam / i
            s += t
        return s

    def solve(n, p):
        lo, up = 0.0, 10.0 * n + 20
        for _ in range(80):
            m = (lo + up) / 2
            lo, up = (m, up) if cdf(m, n) > p else (lo, m)
        return lo
    return (0.0 if k == 0 else solve(k - 1, 1 - a / 2)), solve(k, a / 2)


def binom_p(a, b):
    n, k = a + b, max(a, b)
    return min(1.0, 2 * sum(math.comb(n, i) for i in range(k, n + 1)) / 2 ** n)


def period_ms(x, a, b, lo=2.0, hi=40.0):
    """Период по нормированной автокорреляции x[a:b] (отсчёты 48 кГц)."""
    best, bl = -1.0, 0
    w = x[a:b]
    cs = []
    for L in range(int(lo * 48), int(hi * 48), 2):
        v = x[a + L:b + L]
        num = sum(p * q for p, q in zip(w, v))
        den = math.sqrt(sum(p * p for p in w) * sum(q * q for q in v)) or 1
        cs.append((num / den, L))
    best = max(c for c, _ in cs)
    for i in range(1, len(cs) - 1):
        c, L = cs[i]
        if c >= 0.9 * best and c >= cs[i - 1][0] and c >= cs[i + 1][0]:
            return L / 48, c
    return float('nan'), best


print('== A02: все события (смещения в мс от начала атаки на своём выходе)')
ev, mins = events('tr_m12_A02')
fi, fr, fc = feats('tr_m12_A02')
x = R.decode_first(cases['tr_m12_A02']['input'])
for e in ev:
    k = e['key']
    pi = max(range(e['t'], e['t'] + 20), key=lambda u: fi[k][u])
    pm, pc = period_ms(x, (e['t'] + 10) * 48, (e['t'] + 70) * 48)
    print(f"атака {e['t']/1000:.3f} с: задержка эт. {e['sr']-e['t']} мс, наша {e['sc']-e['t']} мс; пик DI {fi[k][pi]:.1f} dBFS(>1к) на +{pi-e['t']} мс; "
          f"период DI {pm:.1f} мс (r={pc:.2f}); сухой DI: {e['ti']}; эталон все {e['tr']} лишние {e['er']}; наши все {e['tc']} лишние {e['ec']}")
    for name, f, s, ex in (('эт.', fr, e['sr'], e['er']), ('наш', fc, e['sc'], e['ec'])):
        for p in ex:
            u = s + p
            main = max(f[k][s - 2:s + 8])
            dip = min(f[k][u - 8:u])
            print(f"    {name} повтор {u/1000:.3f} с: +{p} мс, пик {f[k][u]:.1f} dBFS, осн. атака {main:.1f} ({f[k][u]-main:+.1f} dB), подъём {f[k][u]-dip:.1f} dB")

n_r = sum(len(e['er']) for e in ev)
n_c = sum(len(e['ec']) for e in ev)
print(f'A02: событий эталон {n_r}, наши {n_c}; {mins*60:.1f} с; в минуту {n_r/mins:.2f} / {n_c/mins:.2f}')
for n, v in (('эт.', n_r), ('наши', n_c)):
    lo, up = poisson_ci(v)
    print(f'  95 % ДИ Пуассона {n}: {lo/mins:.1f}…{up/mins:.1f} в минуту')
print(f'  точный биномиальный тест {n_r} против {n_c}: p = {binom_p(n_r, n_c):.2f}')
print(f"  пики огибающей без вычитания: сухой DI {sum(len(e['ti']) for e in ev)}, эталон {sum(len(e['tr']) for e in ev)}, наши {sum(len(e['tc']) for e in ev)}")

groups = {'A02': ['tr_m12_A02'], 'm12 A01–A06': [f'tr_m12_A0{i}' for i in range(1, 7)],
          'все 30 кейсов': sorted(c for c in cases if re.fullmatch(r'tr_[mp]\d\d_A0\d|v1_dyn_.*', c) and (wavs / f'{c}_plugin_f_c0.wav').exists())}
print('\n== чувствительность: лишних событий эталон / наши')
for rise, tol, hi in [(2, 3, 40), (2.5, 3, 40), (3, 3, 40), (3.5, 3, 40), (4, 3, 40), (5, 3, 40), (6, 3, 40), (3, 2, 40), (3, 5, 40), (3, 8, 40), (3, 3, 30), (3, 3, 50)]:
    row = []
    for g, cs in groups.items():
        a = b = 0
        for c in cs:
            es, _ = events(c, rise, tol, hi)
            a += sum(len(e['er']) for e in es)
            b += sum(len(e['ec']) for e in es)
        row.append(f'{g}: {a}/{b}')
    print(f'подъём ≥{rise} dB, допуск ±{tol} мс, окно 5–{hi} мс | ' + ' | '.join(row))

print('\n== окна вокруг конца ноты 12,40 с (RMS по блокам 1 мс, dBFS)')
for a, b in ((12400, 12440), (12420, 12460), (12440, 12500)):
    f = lambda z: 10 * math.log10(sum(z['pow_ms'][a:b]) / (b - a))  # noqa: E731
    print(f'{a/1000:.2f}–{b/1000:.2f}: DI {f(fi):.1f}, эталон {f(fr):.1f}, наш {f(fc):.1f}')

if len(sys.argv) > 4:
    print('\n== склейки движка около лишних событий A02 (−12)')
    tr = array.array('f')
    tr.frombytes(Path(sys.argv[4]).read_bytes())
    LAT = 58  # рендер с компенсацией задержки: выход[n] = сырой выход[n+58]
    spl = [i for i in range(1, len(tr)) if abs(tr[i] - tr[i - 1]) > 2]
    for e in ev:
        for p in e['ec']:
            a0, a1 = (e['sc'] - 5) * 48 + LAT, (e['sc'] + p + 5) * 48 + LAT
            u = (e['sc'] + p) * 48 + LAT
            src = (u - tr[u]) / 48
            print(f"повтор {(e['sc']+p)/1000:.3f} с: головка читает вход {src/1000:.4f} с (атака DI {e['t']/1000:.3f} с), задержка {tr[u]/48:.1f} мс")
            for i in spl:
                if a0 <= i < a1:
                    print(f"    склейка на выходе {(i-LAT)/48000:.4f} с: {tr[i-1]/48:.1f} → {tr[i]/48:.1f} мс; источник {(i-1-tr[i-1])/48000:.4f} → {(i-tr[i])/48000:.4f} с")
