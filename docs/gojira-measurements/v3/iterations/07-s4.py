#!/usr/bin/env python3
"""07-s4 analysis. Usage (repo root): python3 -I 07-s4.py WORK_DIR REF_DIR1 [REF_DIR2 ...] [-- OUR_DIR]
Reuses the archive S4Drive measurement (regress.py: Nuttall STFT 2048/hop 1024, f0 from the dry sweep) unchanged.
REF_DIRn = fresh Gojira X captures (07-s4-ref.py, 1.5 s lead + REAPER PDC); trimmed and aligned to the archive reference
by cross-correlation before measuring. OUR_DIR = buzzrig_render outputs (--compensate-latency, same grid as archive).
Writes 07-s4-summary.tsv-style output to stdout."""
import importlib.util, math, statistics, subprocess, sys
from pathlib import Path

REG = Path('docs/archive/regression/regress.py').resolve()
sys.argv_saved = sys.argv
sys.argv = [str(REG)]
spec = importlib.util.spec_from_file_location('regress', REG)
m = importlib.util.module_from_spec(spec); sys.modules['regress'] = m; spec.loader.exec_module(m)
A = m.A
SR = 48000
LEAD = 72000
ARCH = Path('docs/archive/v2/runs/2026-12-19-v2/raw/reference')
CASES = [f'pedal_{p}_{v}_S4_-18' for p in (17, 21) for v in ('0', '0.5', '1')]
BANDS = m._S4_BANDS
FLOOR = m._S4_FLOOR


def lag_vs(ref, fresh):
    """lag (samples) such that fresh[LEAD+lag+i] ~ ref[i]: brute-force xcorr on 16000 samples of the loud mid sweep."""
    a = ref[300000:316000]
    best = (-1e30, 0)
    for lag in range(-400, 401):
        o = LEAD + lag + 300000
        seg = fresh[o:o + 16000]
        if len(seg) < 16000:
            continue
        c = sum(x * y for x, y in zip(a, seg))
        if c > best[0]:
            best = (c, lag)
    return best[1]


def measure_samples(l):
    F, IN = m._s4_input()
    rows = m._s4_split(m._s4_power(l), F)
    alias = {}
    for lo, hi in BANDS:
        v = [10 * math.log10(max(ei, 1e-30) / max(ef, 1e-30)) for (f, ef, _, ei, _) in rows if lo <= f < hi]
        alias[(lo, hi)] = statistics.median(v) if v else float('nan')
    bins = {}
    for (f, ef, *_), ie in zip(rows, IN):
        if 65 <= f <= 8000 and ef > 0 and ie[1] > 0:
            bins.setdefault(round(6 * math.log2(f / 65)), []).append(10 * math.log10(ef / ie[1]))
    fr = {b: statistics.median(v) for b, v in bins.items()}
    seg = l[m._S4_A:m._S4_B]
    mean, rms = sum(seg) / len(seg), A.rms(seg)
    return {'alias': alias, 'fr': fr, 'dc': A.db(abs(mean) / rms) if rms > 0 else float('nan'),
            'level': A.db(A.rms(l))}


def fr_diff(a, b):
    d = [a['fr'][k] - b['fr'][k] for k in sorted(a['fr']) if k in b['fr']]
    off = statistics.median(d)
    dev = [x - off for x in d]
    return off, math.sqrt(sum(x * x for x in dev) / len(dev)), max(abs(x) for x in dev)


def alias_diff(a, b):
    return {k: max(a['alias'][k], FLOOR) - max(b['alias'][k], FLOOR) for k in a['alias']}


def main():
    args = sys.argv_saved[1:]
    work = Path(args[0]); refs = []
    ours = None
    rest = args[1:]
    if '--' in rest:
        i = rest.index('--'); refs, ours = rest[:i], rest[i + 1]
    else:
        refs = rest
    work.mkdir(parents=True, exist_ok=True)
    out = {}
    for case in CASES:
        arch = ARCH / f'{case}.wav'
        L0 = A.decode(arch)[0]
        out[case] = {'archive': measure_samples(L0)}
        for k, d in enumerate(refs, 1):
            fresh = A.decode(Path(d) / f'{case}_r1.wav')[0]
            lag = lag_vs(L0, fresh)
            trimmed = fresh[LEAD + lag:]
            out[case][f'fresh{k}'] = measure_samples(trimmed)
            out[case][f'fresh{k}']['lag'] = lag
        if ours:
            out[case]['ours'] = measure_samples(A.decode(Path(ours) / f'{case}_plugin_f_c0.wav')[0])
    # ---- analysis sensitivity: STFT grid shifted by half a hop (512), f0 grid recomputed from the dry sweep
    if ours:
        a0, b0 = m._S4_A, m._S4_B
        m._S4_A, m._S4_B, m._S4_IN = a0 + 512, b0 + 512, None
        for case in CASES:
            out[case]['archive_s'] = measure_samples(A.decode(ARCH / f'{case}.wav')[0])
            out[case]['ours_s'] = measure_samples(A.decode(Path(ours) / f'{case}_plugin_f_c0.wav')[0])
        m._S4_A, m._S4_B, m._S4_IN = a0, b0, None
        print('# analysis grid shift +512: change of (ours - archive) metrics vs unshifted')
        print('case\td_fr_rms\td_fr_off\td_alias(max over bands)\td_dc')
        for case in CASES:
            o0, r0, _ = fr_diff(out[case]['ours'], out[case]['archive'])
            o1, r1, _ = fr_diff(out[case]['ours_s'], out[case]['archive_s'])
            d0 = alias_diff(out[case]['ours'], out[case]['archive']); d1 = alias_diff(out[case]['ours_s'], out[case]['archive_s'])
            print(f"{case}\t{r1 - r0:+.3f}\t{o1 - o0:+.3f}\t{max(abs(d1[k] - d0[k]) for k in BANDS[:4]):.2f}\t"
                  f"{out[case]['ours_s']['dc'] - out[case]['ours']['dc']:+.2f}")
        print()
    # ---- report
    print('# per case: reference repeatability (fresh vs archive, fresh vs fresh)')
    print('case\tpair\tfr_off\tfr_rms\tfr_max\talias05-1\talias1-2\talias2-4\talias4-8\tdc_a\tdc_b\tlag')
    keys = [k for k in out[CASES[0]] if k.startswith('fresh')]
    pairs = [('archive', k) for k in keys] + [(a, b) for i, a in enumerate(keys) for b in keys[i + 1:]]
    summ = {}
    for case in CASES:
        for a, b in pairs:
            o, r, mx = fr_diff(out[case][b], out[case][a])
            ad = alias_diff(out[case][b], out[case][a])
            summ.setdefault((a == 'archive'), []).append((case, a, b, o, r, mx, ad))
            print(f"{case}\t{a}-{b}\t{o:.3f}\t{r:.3f}\t{mx:.3f}\t" + '\t'.join(f'{ad[k]:.2f}' for k in BANDS[:4]) +
                  f"\t{out[case][a]['dc']:.1f}\t{out[case][b]['dc']:.1f}\t{out[case][b].get('lag', '')}")
    if ours:
        print('\n# ours vs archive and vs each fresh reference')
        print('case\tref\tfr_off\tfr_rms\tfr_max\tlevel_ours-ref\tdc_ref\tdc_ours')
        for case in CASES:
            for k in ['archive'] + keys:
                o, r, mx = fr_diff(out[case]['ours'], out[case][k])
                print(f"{case}\t{k}\t{o:.3f}\t{r:.3f}\t{mx:.3f}\t{out[case]['ours']['level'] - out[case][k]['level']:.2f}\t"
                      f"{out[case][k]['dc']:.1f}\t{out[case]['ours']['dc']:.1f}")
        print('\n# fr deviation by 1/6-oct bin, ours - mean(reference captures), offset removed')
        for case in CASES:
            refs_fr = {b: statistics.mean(out[case][k]['fr'][b] for k in ['archive'] + keys) for b in out[case]['archive']['fr']}
            d = {b: out[case]['ours']['fr'][b] - refs_fr[b] for b in refs_fr if b in out[case]['ours']['fr']}
            off = statistics.median(d.values())
            print(case + '\t' + ' '.join(f"{65 * 2 ** (b / 6):.0f}:{d[b] - off:+.1f}" for b in sorted(d)))
        print('\n# alias (dBc, band medians): archive / fresh mean / ours')
        for case in CASES:
            print(case + '\t' + ' | '.join(f"{lo / 1000:g}-{hi / 1000:g}k {out[case]['archive']['alias'][(lo, hi)]:.1f}/"
                  f"{statistics.mean(out[case][k]['alias'][(lo, hi)] for k in keys):.1f}/{out[case]['ours']['alias'][(lo, hi)]:.1f}"
                  for lo, hi in BANDS))
    import json
    json.dump({c: {k: {'alias': {f'{a}-{b}': v for (a, b), v in d['alias'].items()}, 'fr': d['fr'], 'dc': d['dc'], 'level': d['level']}
                   for k, d in v.items()} for c, v in out.items()}, open(work / '07-s4-measure.json', 'w'))


main()
