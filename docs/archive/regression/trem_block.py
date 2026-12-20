# ---------------------------------------------------------------- TransposeTrem: tremolo / fast repeats
TREM_IOI_MAX = 90        # ms: consecutive onsets closer than this form a tremolo run
TREM_MIN_NOTES = 8       # notes per run
TREM_LAG_MAX = 45        # ms: search range of the per-run output lag (splice head delay up to ~35 ms)
TREM_TAIL = (15, 60)     # ms after the end of a run (+ lag) for the note-end echo
TREM_SYN = [(50, 40), (50, 250), (70, 40), (70, 250), (100, 40), (100, 250)]   # (IOI ms, decay tau ms)
TREM_SYN_F0 = [82.41, 110.0, 196.0]
TREM_SYN_ST = [-12, -5, 7]


def trem_synth(path, ioi_ms, tau_ms):
    """Tremolo test signal (48 kHz mono float WAV): for each f0 in TREM_SYN_F0 a 1.0 s run of identical plucks every
    ioi_ms — 20 harmonics 1/h with fixed random phases (no per-period click), 1 ms attack, exp. decay tau_ms, plus a
    1.5 ms noise pick transient — then a hard stop (last pluck cut by a 3 ms fade) and 0.35 s of near-silence
    (−100 dBFS dither). Deterministic (fixed seed)."""
    import array
    import random
    rng = random.Random(1234)
    sr = SR
    n_ioi = int(ioi_ms * sr / 1000)
    ph = [rng.uniform(0, 2 * math.pi) for _ in range(21)]
    pick = [rng.uniform(-1, 1) * math.exp(-i / (0.0005 * sr)) for i in range(int(0.0015 * sr))]
    x = array.array('f', [0.0] * int(0.3 * sr))
    for f0 in TREM_SYN_F0:
        note = []
        for i in range(n_ioi):
            t = i / sr
            env = min(1.0, t / 0.001) * math.exp(-t / (tau_ms / 1000))
            v = env * sum(math.sin(2 * math.pi * f0 * h * t + ph[h]) / h ** 1.5 for h in range(1, 21) if f0 * h < 0.45 * sr) / 2.0
            if i < len(pick):
                v += 0.8 * pick[i]
            note.append(0.3 * v)
        for _ in range(int(1000 / ioi_ms)):
            x.extend(note)
        fade = int(0.003 * sr)
        for i in range(fade):
            x[len(x) - fade + i] *= 1 - (i + 1) / fade
        x.extend([0.0] * int(0.35 * sr))
    for i in range(len(x)):
        x[i] += (rng.random() - 0.5) * 2e-5
    data = x.tobytes()
    hdr = b'RIFF' + struct.pack('<I', 36 + len(data)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 3, 1, sr, sr * 4, 4, 32) \
        + b'data' + struct.pack('<I', len(data))
    tmp = Path(str(path) + '.part')
    tmp.write_bytes(hdr + data)
    tmp.rename(path)


def trem_syn_runs(ioi_ms):
    """Exact pluck times (ms) of trem_synth: 0.3 s lead-in, per f0 int(1000/ioi) plucks, then 0.35 s silence."""
    n = int(1000 / ioi_ms)
    n_ioi = int(ioi_ms * SR / 1000)
    runs, pos = [], int(0.3 * SR)
    for _ in TREM_SYN_F0:
        runs.append([round(1000 * (pos + k * n_ioi) / SR) for k in range(n)])
        pos += n * n_ioi + int(0.35 * SR)
    return runs


def trem_cases(plan, scratch):
    """Real tremolo in the DI references (A02 rhythm 1, A03 rhythm 2: runs of 48–60 ms picking) for −12/−5/+7,
    plus synthetic tremolo with hard stops (no reference: absolute checks)."""
    out = [dict(r, ref=str(RUN / 'raw/reference' / f"{r['case']}.wav"), trem={'syn': False}) for r in plan
           if r['block'] == 'Transpose' and re.fullmatch(r'tr_(m12|m05|p07)_A0[23]', r['case'])]
    d = Path(scratch).parent / 'trem-inputs'
    d.mkdir(parents=True, exist_ok=True)
    for ioi, tau in TREM_SYN:
        f = d / f'trem_syn_ioi{ioi}_tau{tau}_v3.wav'
        if not f.exists():
            trem_synth(f, ioi, tau)
        for st in TREM_SYN_ST:
            out.append({'case': f'trem_syn_ioi{ioi}_tau{tau}_{st:+03d}', 'block': 'Transpose', 'input': str(f), 'group': 'TREM',
                        'mode': 'Mono', 'params': {4: (st + 12) / 24}, 'ref': None,
                        'ours_override': {'transpose': float(st), 'chug': 0.0, 'stereoIn': 0},
                        'trem': {'syn': True, 'ioi': ioi, 'tau': tau, 'runs': trem_syn_runs(ioi)}})
    return out


def trem_runs(hf_db):
    """Onsets (hf rise ≥8 dB within 10 ms, above max−40 dB, ≥30 ms apart) grouped into runs of ≥TREM_MIN_NOTES
    with every inter-onset interval ≤ TREM_IOI_MAX. Returns list of onset lists (ms)."""
    mx = max(hf_db)
    on, last = [], -10 ** 9
    for u in range(10, len(hf_db)):
        if hf_db[u] - min(hf_db[u - 10:u]) >= 8 and hf_db[u] > mx - 40 and u - last >= 30:
            on.append(u)
            last = u
    runs, cur = [], on[:1]
    for a, b in zip(on, on[1:]):
        if b - a <= TREM_IOI_MAX:
            cur.append(b)
        else:
            if len(cur) >= TREM_MIN_NOTES:
                runs.append(cur)
            cur = [b]
    if len(cur) >= TREM_MIN_NOTES:
        runs.append(cur)
    return runs


def _db_mean(pw, a, b):
    a, b = max(0, a), min(len(pw), b)
    return 10 * math.log10(max(sum(pw[a:b]) / max(1, b - a), 1e-20)) if b > a else float('nan')


def _run_lag(fi, fo, a, b):
    """Output lag (ms) over [a, b): max normalized correlation of the 1-ms power envelopes in dB, lags 0..TREM_LAG_MAX."""
    u = [10 * math.log10(max(v, 1e-12)) for v in fi['pow_ms'][a:b]]
    best, bl = -2.0, 0
    for L in range(0, TREM_LAG_MAX + 1):
        if b + L > len(fo['pow_ms']):
            break
        v = [10 * math.log10(max(w, 1e-12)) for w in fo['pow_ms'][a + L:b + L]]
        c = _corr(u, v)
        if c > best:
            best, bl = c, L
    return bl, best


def _trem_onsets(hf, a, b, floor, gap=15):
    """HF-envelope onsets in [a, b): rise ≥8 dB over the minimum of the previous 10 ms, above `floor` dB, ≥gap ms apart."""
    on, last = [], -10 ** 9
    for u in range(max(10, a), min(b, len(hf))):
        if hf[u] - min(hf[u - 10:u]) >= 8 and hf[u] > floor and u - last >= gap:
            on.append(u)
            last = u
    return on


def trem_eval(fi, fo, runs, tail):
    """Metrics of one output (reference or candidate) against the input over the tremolo runs. Every input pick is
    matched to an output onset at run lag −10…+15 ms (the splice head delay wanders); unmatched picks = lost attacks,
    unmatched output onsets = extra attacks (fragment echo); note levels and holes (dropouts: ≥DI_DIP_DB deeper than
    in the input) are taken between matched onsets."""
    ho = fo['hf_db']
    floor_o = max(ho) - 40
    lv, holes, drops, lost, extra, n_notes, tails, lev = [], [], 0, 0, 0, 0, [], []
    for run in runs:
        ioi = int(statistics.median([b - a for a, b in zip(run, run[1:])]))
        a, b = run[0], run[-1] + ioi
        outs = _trem_onsets(ho, a - 10, b + TREM_LAG_MAX + 15, floor_o)
        near = [min((o - s_ for o in outs if -5 <= o - s_ <= TREM_LAG_MAX), key=abs, default=None) for s_ in run]
        near = [v for v in near if v is not None]
        # run lag: median offset of the nearest output onsets (robust on flat sustains); envelope correlation if few
        lag = int(round(statistics.median(near))) if len(near) >= len(run) // 2 else _run_lag(fi, fo, a, b)[0]
        lev.append(_db_mean(fo['pow_ms'], a + lag, b + lag) - _db_mean(fi['pow_ms'], a, b))
        outs = [o for o in outs if a + lag - 10 <= o < b + lag + 15]
        used, pairs = set(), []
        for s_ in run:
            cand = [o for o in outs if o not in used and -10 <= o - (s_ + lag) <= 15]
            if cand:
                o = min(cand, key=lambda o: abs(o - s_ - lag))
                used.add(o)
                pairs.append((s_, o))
            else:
                pairs.append((s_, None))
        n_notes += len(run)
        lost += sum(1 for _, o in pairs if o is None)
        extra += sum(1 for o in outs if o not in used and a + lag <= o < b + lag)
        mp = [(s_, o) for s_, o in pairs if o is not None] + [(b, b + lag)]
        dl = []
        for (s0, o0), (s1, o1) in zip(mp, mp[1:]):
            if s1 - s0 > 2 * ioi or o1 <= o0 + 5:
                continue
            dl.append(_db_mean(fo['pow_ms'], o0, o1) - _db_mean(fi['pow_ms'], s0, s1))
            h = dip_depth(fo['bb_db'], o0 + 2, o1) - dip_depth(fi['bb_db'], s0 + 2, s1)
            holes.append(h)
            if h >= DI_DIP_DB:
                drops += 1
        if dl:
            m = statistics.median(dl)
            lv += [v - m for v in dl]
        if tail:
            # note-end echo: output energy after the stop relative to the run level (only where the input really stops)
            if _db_mean(fi['pow_ms'], b + TREM_TAIL[0], b + TREM_TAIL[1]) - _db_mean(fi['pow_ms'], a, b) < -30:
                tails.append(_db_mean(fo['pow_ms'], b + lag + TREM_TAIL[0], b + lag + TREM_TAIL[1]) - _db_mean(fo['pow_ms'], a + lag, b + lag))
    med = lambda v: statistics.median(v) if v else float('nan')  # noqa: E731
    pct = lambda k: 100.0 * k / n_notes if n_notes else float('nan')  # noqa: E731
    return {'n_runs': len(runs), 'n_notes': n_notes, 'dropouts': drops, 'dropouts_pct': pct(drops), 'lost': lost, 'lost_pct': pct(lost), 'extra': extra,
            'extra_pct': pct(extra),
            'note_spread_db': _pct([abs(v) for v in lv], .9) if lv else float('nan'),
            'hole_max_db': max(holes) if holes else float('nan'),
            'level_db': med(lev), 'tail_db': max(tails) if tails else float('nan'), 'n_tails': len(tails)}


class TransposeTremBlock:
    """Tremolo picking / fast repeats (SplicePitchEngine note-end detector, splice-v11 §2): no dropouts, no extra
    attacks (fragment echo), stable note levels and a clean stop after the run. Real DI vs reference + synthetic."""
    name = 'TransposeTrem'
    plan_block = 'Transpose'
    default_cases = '.*'
    wants_ctx = True
    cases = staticmethod(trem_cases)

    @staticmethod
    def applicable(row):
        return 'trem' in row

    @staticmethod
    def ref_metrics(case, inp, ours):
        return None

    @staticmethod
    def cand_metrics(path, inp, ours, ctx=None):
        fi = di_features(inp)
        syn = ctx['row']['trem']['syn']
        runs = ctx['row']['trem']['runs'] if syn else trem_runs(fi['hf_db'])
        cand = trem_eval(fi, di_features(path), runs, tail=True)
        ref = None if syn else trem_eval(fi, di_features(ctx['ref']), runs, tail=True)
        return {'syn': syn, 'cand': cand, 'ref': ref}

    # metric, key, rule: 'abs' = candidate ≤ limit, 'ref' = candidate ≤ reference + limit, 'absval' = |candidate| ≤ limit,
    # 'info' = no check. Synthetic cases (no reference) use the row '<metric>_syn' with an absolute limit.
    SPEC = [('trem_dropouts_pct', 'dropouts_pct', 'ref'), ('trem_lost_attacks_pct', 'lost_pct', 'info'), ('trem_extra_attacks_pct', 'extra_pct', 'ref'),
            ('trem_note_spread_db', 'note_spread_db', 'ref'), ('trem_level_db', 'level_db', 'absval'),
            ('trem_tail_db', 'tail_db', 'abs')]

    @classmethod
    def compare(cls, ref, cand, tol):
        rows = []
        syn = cand['syn']
        for metric, key, rule in cls.SPEC:
            t = tol.get((metric + ('_syn' if syn else ''), 'point', '', ''))
            c = cand['cand'][key]
            r = cand['ref'][key] if cand['ref'] else None
            if syn and rule == 'ref':
                rule = 'abs'          # no reference for the synthetic tremolo: absolute limit (row <metric>_syn)
            d = (c - r) if (r is not None and c is not None and not math.isnan(c) and not math.isnan(r)) else None
            ok = ''
            if t and t['status'] == 'active' and c is not None and not math.isnan(c):
                lim = float(t['limit'])
                if rule == 'ref' and r is not None and not math.isnan(r):
                    ok = c <= r + lim
                elif rule == 'abs':
                    ok = c <= lim
                elif rule == 'absval':
                    ok = abs(c) <= lim
            rows.append({'point': 'case', 'hz': '', 'metric': metric, 'reference': r, 'candidate': c, 'delta': d,
                         'tolerance': tol_text(t), 'pass': ok})
        rows[0]['detail'] = cand
        return rows

    @staticmethod
    def aggregate(rows, tol):
        det = [r['detail'] for r in rows if 'detail' in r]
        out = []
        for syn, tag in ((False, 'real'), (True, 'syn')):
            ds = [d for d in det if d['syn'] == syn]
            if not ds:
                continue
            notes = sum(d['cand']['n_notes'] for d in ds)
            rnotes = sum(d['ref']['n_notes'] for d in ds) if not syn else None
            out.append({'point': tag, 'hz': '', 'metric': 'trem_notes_' + tag, 'reference': rnotes, 'candidate': notes, 'delta': None,
                        'tolerance': 'info', 'pass': ''})
            out.append({'point': tag, 'hz': '', 'metric': 'trem_dropouts_pct_' + tag, 'reference': 100.0 * sum(d['ref']['dropouts'] for d in ds) / rnotes if not syn and rnotes else None,
                        'candidate': 100.0 * sum(d['cand']['dropouts'] for d in ds) / notes if notes else float('nan'), 'delta': None, 'tolerance': 'info', 'pass': ''})
            out.append({'point': tag, 'hz': '', 'metric': 'trem_extra_attacks_pct_' + tag,
                        'reference': 100.0 * sum(d['ref']['extra'] for d in ds) / rnotes if not syn and rnotes else None,
                        'candidate': 100.0 * sum(d['cand']['extra'] for d in ds) / notes if notes else float('nan'), 'delta': None,
                        'tolerance': 'info', 'pass': ''})
            tails = [d['cand']['tail_db'] for d in ds if not math.isnan(d['cand']['tail_db'])]
            out.append({'point': tag, 'hz': '', 'metric': 'trem_tail_db_max_' + tag, 'reference': None,
                        'candidate': max(tails) if tails else float('nan'), 'delta': None, 'tolerance': 'info', 'pass': ''})
        failed = [r for r in rows if r.get('pass') is False]
        out.append({'point': '*', 'hz': '', 'metric': 'failed_points', 'reference': 0.0, 'candidate': float(len(failed)), 'delta': float(len(failed)),
                    'tolerance': f"0 из {sum(1 for r in rows if r.get('pass') in (True, False))}", 'pass': not failed})
        return out

    @staticmethod
    def summary(results):
        L = ['## Тремоло по кейсам', '',
             '| Режим | Кейс | серий / нот | провалы эт./канд., % нот | потерянные атаки эт./канд., % | лишние атаки эт./канд., % | разброс нот p90 эт./канд., dB | уровень серии эт./канд., dB | хвост после стопа эт./канд., dB |',
             '|---|---|---:|---:|---:|---:|---:|---:|---:|']
        for r in results:
            if r['case'] == '*' or 'detail' not in r:
                continue
            c, e = r['detail']['cand'], r['detail']['ref'] or {}
            g = lambda k: f2(e.get(k)) if e else '—'  # noqa: E731
            L.append(f"| {r['mode']} | {r['case']} | {c['n_runs']} / {c['n_notes']} | {g('dropouts_pct')} / {f2(c['dropouts_pct'])} | {g('lost_pct')} / {f2(c['lost_pct'])} | {g('extra_pct')} / {f2(c['extra_pct'])} | "
                     f"{g('note_spread_db')} / {f2(c['note_spread_db'])} | {g('level_db')} / {f2(c['level_db'])} | {g('tail_db')} / {f2(c['tail_db'])} |")
        return L


TransposeTremBlock.prepare = staticmethod(lambda: di_lib())  # compile the C helper once before the workers start
