"""10-wow · офлайн: быстрые движения WOW Pedal и автоматизация WOW Mix при блоках 64..8192 (buzzrig_render).

    uv run --with numpy python3 10-wow-offline.py WORKDIR RENDER_BIN [--only NAME]

Вход: синус 200 Hz (период 240 отсчётов при 48 кГц), -18 dBFS, 8 с, 48 кГц, стерео. WOW Mode = Octave (+12 st при Pedal 100 %),
все секции кроме Pitch выключены (--all-off, затем pitchSecOn=1 wowOn=1). Автоматизация задана через --automate-env: рендерер
выставляет значение один раз на блок (в начале блока), как хост без sample-accurate автоматизации.

Критерии (зафиксированы до прогона, см. 10-wow.md):
  A  статика: результат не зависит от размера блока (макс |y_B - y_512| <= 1e-6 абс.; иначе FAIL с числом).
  B  скачки: |x[n]-x[n-1]| <= 1.15*A*2*pi*f_max/fs и |d2| <= 1.5*A*(2*pi*f_max/fs)^2 везде кроме первых 0.4 с; счёт нарушений и на границах блоков.
  C  пропуски (Pedal, Mix=100): RMS в окнах 5 мс отличается от A/sqrt2 не более чем на -3 дБ (для t > 0.4 с).
  D  Pedal: измеренная частота (аналитический сигнал, сглаж. 2 мс) против модели «значение на блок + сглаживание 5 мс»: p95 <= 15 цент; info: против идеальной непрерывной огибающей.
  E  Mix: демодуляция 200/400 Гц (окно 20 мс) против модели линейного скольжения по блоку: макс. ошибка <= 0.05 от A (сценарии без Mix <= 1 %).
  F  задержка: измеренная (импульс) против getLatencySamples(): |diff| <= 1 отсчёт.
  G  педаль до перегруза: при Fifth, Mix 50 %, OD включён появляется комбинационная составляющая |f_wet - f_dry|, которой нет при OD выкл. и которая невозможна, если OD стоит ДО WOW.
"""
import os, struct, subprocess, sys, json
import numpy as np

SR = 48000
F0 = 200.0
A = 10 ** (-18 / 20)
DUR = 8.0
BLOCKS = [64, 512, 1024, 4096, 8192]
work = os.path.abspath(sys.argv[1]); RENDER = sys.argv[2]
ONLY = sys.argv[sys.argv.index('--only') + 1] if '--only' in sys.argv else None
os.makedirs(work, exist_ok=True)


def write_wav(path, sig):
    inter = np.empty(len(sig) * 2, dtype='<f4'); inter[0::2] = sig; inter[1::2] = sig
    d = inter.tobytes()
    with open(path, 'wb') as f:
        f.write(b'RIFF' + struct.pack('<I', 36 + len(d)) + b'WAVE' + b'fmt ' + struct.pack('<IHHIIHH', 16, 3, 2, SR, SR * 8, 8, 32)
                + b'data' + struct.pack('<I', len(d)) + d)


def read_wav(path):
    raw = open(path, 'rb').read(); pos = 12; fmt = data = None
    while pos < len(raw):
        cid = raw[pos:pos + 4]; csz = struct.unpack('<I', raw[pos + 4:pos + 8])[0]
        if cid == b'fmt ': fmt = struct.unpack('<HHIIHH', raw[pos + 8:pos + 24])
        elif cid == b'data': data = raw[pos + 8:pos + 8 + csz]
        pos += 8 + csz + (csz & 1)
    assert fmt[0] in (3, 0xFFFE) and fmt[5] == 32, fmt
    a = np.frombuffer(data, dtype='<f4').reshape(-1, fmt[1]).astype(np.float64)
    return a[:, 0], a[:, 1]


def env_str(points):  # [(t, v, hold)]
    return ','.join(f'{t:.6f}:{v:.4f}:{1 if h else 0}' for t, v, h in points)


def env_at(points, t):
    if t <= points[0][0]: return points[0][1]
    for k in range(len(points) - 1):
        if t < points[k + 1][0]:
            a, b = points[k], points[k + 1]
            return a[1] if (a[2] or b[0] <= a[0]) else a[1] + (b[1] - a[1]) * (t - a[0]) / (b[0] - a[0])
    return points[-1][1]


def tri(t0, t1, half, lo, hi):
    pts = [(t0, lo, False)]; t = t0; up = True
    while t + half <= t1 + 1e-9:
        t += half; pts.append((t, hi if up else lo, False)); up = not up
    return pts


# --- сценарии -------------------------------------------------------------------------------------------------------
# kind: 'static' | 'pedal' | 'mix' | 'chain'; pedal/mix: статическое значение или огибающая (список точек)
SC = {}
SC['static_p100_m100'] = dict(kind='static', pedal=100, mix=100)
SC['static_p50_m50'] = dict(kind='static', pedal=50, mix=50)
SC['static_p0_m100'] = dict(kind='static', pedal=0, mix=100)
SC['pedal_step'] = dict(kind='pedal', pedal=[(0, 0, True), (3, 100, True), (6, 0, True)], mix=100)
SC['pedal_ramp2s'] = dict(kind='pedal', pedal=[(0, 0, False), (1, 0, False), (3, 100, False), (4, 100, False)], mix=100)
SC['pedal_tri150'] = dict(kind='pedal', pedal=[(0, 0, True)] + tri(1.0, 7.0, 0.150, 0, 100), mix=100)   # 150 мс полупериод
SC['pedal_saw50'] = dict(kind='pedal', pedal=[(0, 0, True), (1.0, 0, False)] + sum([[(1.0 + 0.1 * k + 0.0499, 100, False), (1.0 + 0.1 * k + 0.05, 0, False), (1.0 + 0.1 * (k + 1), 0, False)] for k in range(20)], [])[:-1], mix=100)
SC['mix_step'] = dict(kind='mix_gate', pedal=100, mix=[(0, 0, True), (3, 100, True), (6, 0, True)])
SC['mix_ramp2s'] = dict(kind='mix', pedal=100, mix=[(0, 10, False), (1, 10, False), (3, 100, False), (4, 100, False), (6, 10, False)])
SC['mix_tri100'] = dict(kind='mix', pedal=100, mix=[(0, 10, True)] + tri(1.0, 7.0, 0.100, 10, 100))
SC['mix_tri50_0'] = dict(kind='mix_gate', pedal=100, mix=[(0, 0, True)] + tri(1.0, 7.0, 0.050, 0, 100))   # через 0: ворота mix > 0.01
SC['chain_pedal_tri_od'] = dict(kind='chain', pedal=[(0, 0, True)] + tri(1.0, 7.0, 0.150, 0, 100), mix=100, extra=['preFxSecOn=1', 'odOn=1', 'odDrive=8', 'odLevel=4'])
if ONLY: SC = {k: v for k, v in SC.items() if k == ONLY}

n = int(SR * DUR); t = np.arange(n) / SR
x = (A * np.sin(2 * np.pi * F0 * t)).astype(np.float32); write_wav(os.path.join(work, 'sine200.wav'), x)
x = x.astype(np.float64)


def render(name, block, sc, in_wav, tag='', prepare=None, extra=None, tail=0.5, mode=1):
    out = os.path.join(work, f'{name}{tag}_b{block}.wav')
    cmd = [RENDER, '--in', in_wav, '--out', out, '--block', str(block), '--all-off', '--quiet', '--print-latency',
           '--tail-sec', str(tail), '--set', 'pitchSecOn=1', '--set', 'wowOn=1', '--set', f'wowMode={mode}']
    if prepare: cmd += ['--prepare-block', str(prepare)]
    for e in (extra or []): cmd += ['--set', e]
    for pid in ('pedal', 'mix'):
        v = sc[pid]; key = 'wowPedal' if pid == 'pedal' else 'wowMix'
        if isinstance(v, list): cmd += ['--automate-env', f'{key}={env_str(v)}', '--set', f'{key}={v[0][1]}']
        else: cmd += ['--set', f'{key}={v}']
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0: raise RuntimeError(r.stderr)
    lat = int([l.split('\t')[1] for l in r.stdout.splitlines() if l.startswith('latency_samples')][0])
    yl, yr = read_wav(out); os.remove(out)   # диск почти полон: WAV не храним
    return yl[:n], yr[:n], lat


def block_start_values(points, block, nn):
    """значение огибающей в начале блока (как в рендерере), на каждый отсчёт."""
    v = np.empty(nn)
    for pos in range(0, nn, block):
        v[pos:pos + block] = env_at(points, pos / SR)
    return v


def inst_freq(y, smooth_ms=2.0):
    Y = np.fft.fft(y); h = np.zeros(len(y)); h[0] = 1; h[len(y) // 2] = 1; h[1:len(y) // 2] = 2
    z = np.fft.ifft(Y * h); ph = np.unwrap(np.angle(z))
    f = np.diff(ph, prepend=ph[0]) * SR / (2 * np.pi)
    k = max(1, int(SR * smooth_ms / 1000)); ker = np.ones(k) / k
    return np.convolve(f, ker, mode='same')


def model_ratio(points, block, nn, st_full=12.0):
    """цель = st_full * pedal/100 на блок; сглаживание 1-pole 5 мс на отсчёт (SplicePitchEngine::ratioSmooth_)."""
    tgt = 2 ** (st_full * block_start_values(points, block, nn) / 100 / 12)
    a = 1 - np.exp(-1 / (0.005 * SR)); r = np.empty(nn); cur = tgt[0]
    for i in range(nn):
        cur += a * (tgt[i] - cur); r[i] = cur
    return r


def jumps(y, fmax, skip=0.4, block=None):
    s = int(skip * SR); y = y[:len(y) - int(0.1 * SR)]; d1 = np.abs(np.diff(y)); d2 = np.abs(np.diff(y, 2))
    b1 = 1.15 * A * 2 * np.pi * fmax / SR; b2 = 1.5 * A * (2 * np.pi * fmax / SR) ** 2
    v1 = np.where(d1[s:] > b1)[0] + s + 1; v2 = np.where(d2[s:] > b2)[0] + s + 1
    res = dict(max_d1=float(d1[s:].max()), bound_d1=b1, n_d1=int(len(v1)), max_d2=float(d2[s:].max()), bound_d2=b2, n_d2=int(len(v2)))
    if block:
        bnd = lambda v: int(np.sum((v % block) <= 1)) if len(v) else 0
        res['n_d1_at_block_edges'] = bnd(v1); res['n_d2_at_block_edges'] = bnd(v2)
    res['worst_t'] = float((np.argmax(d1[s:]) + s + 1) / SR)
    return res


def rms_dips(y, lo_db=-3.0, skip=0.4):
    y = y[:len(y) - int(0.1 * SR)]; w = int(0.005 * SR); e = np.convolve(y ** 2, np.ones(w) / w, mode='valid')
    e = e[int(skip * SR):]; db = 10 * np.log10(np.maximum(e, 1e-30) / (A ** 2 / 2))
    return float(db.min()), float(db.max()), int(np.sum(db < lo_db)), float((np.argmin(db) + int(skip * SR)) / SR)


def demod(y, f, win=960, hop=48):
    nn = len(y); tt = np.arange(nn) / SR
    z = y * np.exp(-2j * np.pi * f * tt)
    c = np.cumsum(np.concatenate([[0], z])); idx = np.arange(0, nn - win, hop)
    m = (c[idx + win] - c[idx]) / win
    return (idx + win / 2) / SR, 2 * np.abs(m)


def mix_model(points, block, nn):
    """линейное скольжение по хост-блоку от значения прошлого блока к значению начала текущего (setMix(mix, numSamples))."""
    tgt = block_start_values(points, block, nn) / 100
    m = np.empty(nn); prev = tgt[0]
    for pos in range(0, nn, block):
        nb = min(block, nn - pos); cur = tgt[pos]
        m[pos:pos + nb] = prev + (cur - prev) * (np.arange(1, nb + 1) / nb); prev = cur
    return m


def smooth_like_demod(m, win=960, hop=48):
    c = np.cumsum(np.concatenate([[0], m])); idx = np.arange(0, len(m) - win, hop)
    return (c[idx + win] - c[idx]) / win


results = []
def verdict(name, ok, msg):
    results.append((name, ok)); print(f"{'PASS' if ok else 'FAIL'}  {name}: {msg}")
def info(name, msg): print(f'INFO  {name}: {msg}')

in_wav = os.path.join(work, 'sine200.wav')
print(f'# render={RENDER}  SR={SR} f0={F0} A={A:.5f} dur={DUR}s blocks={BLOCKS}')

for name, sc in SC.items():
    print(f'\n== {name}  kind={sc["kind"]}')
    ys = {}
    for b in BLOCKS:
        yl, yr, lat = render(name, b, sc, in_wav, extra=sc.get('extra'))
        ys[b] = yl
        if np.max(np.abs(yl - yr)) > 0: info(f'{name} b{b}', f'L != R max {np.max(np.abs(yl-yr)):.3e}')
        if not np.all(np.isfinite(yl)): verdict(f'{name} b{b} finite', False, 'NaN/Inf')
    nn = min(len(v) for v in ys.values()); lat = lat
    ref = ys[512][:nn]
    print(f'   reported latency {lat} samples')
    # A: независимость от блока
    for b in BLOCKS:
        d = float(np.max(np.abs(ys[b][:nn] - ref)))
        rms = float(np.sqrt(np.mean((ys[b][:nn] - ref) ** 2)))
        rdb = 20 * np.log10(max(rms, 1e-30) / (A / np.sqrt(2)))
        if sc['kind'] == 'static':
            if b != 512: verdict(f'{name} A block-independence b{b} vs 512', d <= 1e-6, f'max|diff| {d:.3e}  rms {rdb:.1f} dB re signal')
        else:
            if b != 512: info(f'{name} b{b} vs 512', f'max|diff| {d:.3e}  rms diff {rdb:.1f} dB re signal (автоматизация квантуется блоком — ожидаемо)')
    # B: скачки, C: пропуски
    fmax = 400.0 if sc['kind'] != 'static' or sc['pedal'] >= 50 else 200.0
    if sc['kind'] == 'static' and sc['pedal'] == 50: fmax = 200.0 * 2 ** 0.5 if sc['mix'] <= 100 else 400
    if sc['kind'] == 'static' and sc['pedal'] == 50: fmax = 400.0
    if sc['kind'] == 'chain':
        m64 = jumps(ys[64][:nn], fmax, block=64)['max_d1']
        for b in BLOCKS:
            jb = jumps(ys[b][:nn], fmax, block=b)
            verdict(f'{name} B1c max|d1| vs b64 control b{b}', jb['max_d1'] <= 1.15 * m64, f"max|d1| {jb['max_d1']:.5f} против b64 {m64:.5f} (x{jb['max_d1']/m64:.2f}); после OD слопа-граница чистой синусоиды неприменима")
    for b in (BLOCKS if sc['kind'] != 'chain' else []):
        j = jumps(ys[b][:nn], fmax, block=b)
        verdict(f'{name} B1 steps |d1| b{b}', j['n_d1'] == 0, f"max|d1| {j['max_d1']:.5f} (bound {j['bound_d1']:.5f}, x{j['max_d1']/j['bound_d1']*1.15:.2f} от макс. наклона) нарушений {j['n_d1']}, на краях блоков {j['n_d1_at_block_edges']}, худший t={j['worst_t']:.3f} с")
        verdict(f'{name} B2 kinks |d2| b{b}', j['n_d2'] == 0, f"max|d2| {j['max_d2']:.5f} (bound {j['bound_d2']:.5f}) нарушений {j['n_d2']}, на краях блоков {j['n_d2_at_block_edges']} (контроль: b64)")
    if sc['kind'] in ('static', 'pedal', 'chain') and sc['mix'] == 100 and sc['kind'] != 'chain':
        for b in BLOCKS:
            mn, mx, nd, tm = rms_dips(ys[b][:nn])
            verdict(f'{name} C dropouts b{b}', mn >= -3.0, f'RMS окон 5 мс: min {mn:.2f} dB (t={tm:.3f}) max {mx:.2f} dB re A/sqrt2, окон < -3 dB: {nd}')
    # D: частота против модели
    if sc['kind'] == 'pedal':
        for b in BLOCKS:
            f = inst_freq(ys[b][:nn]); s0, s1 = int(0.5 * SR), int((DUR - 0.2) * SR)
            mod = F0 * model_ratio(sc['pedal'], b, nn)
            ideal = F0 * 2 ** (12 * np.array([env_at(sc['pedal'], i / SR) for i in range(0, nn)]) / 100 / 12) if False else None
            ce = 1200 * np.log2(np.maximum(f[s0:s1], 1e-3) / mod[s0:s1])
            # идеальная непрерывная огибающая (на сетке 1 мс, затем повтор)
            tg = np.arange(nn) / SR
            ip = np.interp(tg, np.arange(0, DUR + 1, 0.001), [env_at(sc['pedal'], q) for q in np.arange(0, DUR + 1, 0.001)])
            idl = F0 * 2 ** (ip / 100)
            ci = 1200 * np.log2(np.maximum(f[s0:s1], 1e-3) / idl[s0:s1])
            # mid-block исключений: окно ±3 мс вокруг шагов модели не исключаем — это и есть измерение
            p95 = float(np.percentile(np.abs(ce), 95)); med = float(np.median(np.abs(ce)))
            verdict(f'{name} D pitch vs block-model b{b}', p95 <= 15.0, f'|ошибка| медиана {med:.1f} p95 {p95:.1f} max {np.max(np.abs(ce)):.0f} цент')
            info(f'{name} b{b}', f'против идеальной непрерывной огибающей: медиана {np.median(np.abs(ci)):.1f} p95 {np.percentile(np.abs(ci),95):.1f} max {np.max(np.abs(ci)):.0f} цент (квантование блоком {b/SR*1000:.1f} мс)')
    # E: Mix
    if sc['kind'] in ('mix', 'mix_gate'):
        for b in BLOCKS:
            tD, D = demod(ys[b][:nn], F0); tW, W = demod(ys[b][:nn], 2 * F0)
            M = smooth_like_demod(mix_model(sc['mix'], b, nn)); i0 = int(0.5 * SR / 48)
            eW = np.abs(W / A - M)[i0:]; eD = np.abs(D / A - (1 - M))[i0:]
            tt = tW[i0:]
            if sc['kind'] == 'mix':
                verdict(f'{name} E mix tracking b{b}', max(eW.max(), eD.max()) <= 0.05, f'макс. |W/A - M| {eW.max():.3f} (t={tt[np.argmax(eW)]:.3f}), |D/A - (1-M)| {eD.max():.3f} (t={tt[np.argmax(eD)]:.3f})')
            else:
                info(f'{name} b{b}', f'(ворота mix>0.01 → перезапуск движка) макс. |W/A - M| {eW.max():.3f} (t={tt[np.argmax(eW)]:.3f}), |D/A - (1-M)| {eD.max():.3f}; суммарная мощность D²+W² min {np.min((D**2+W**2)[i0:])/A**2:.3f} A² (ожид. >=0.5)')
            if name == 'mix_step':
                # время нарастания wet после шага 0→100 в t=3 с и спада после 6 с
                i3 = np.searchsorted(tW, 3.0); seg = W[i3:i3 + 400] / A; r90 = (np.argmax(seg >= 0.9) * 48 / SR * 1000) if np.any(seg >= 0.9) else float('nan')
                i6 = np.searchsorted(tW, 6.0); seg = W[i6:i6 + 400] / A; f10 = (np.argmax(seg <= 0.1) * 48 / SR * 1000) if np.any(seg <= 0.1) else float('nan')
                info(f'{name} b{b}', f'wet 0→90% через {r90:.0f} мс после шага; wet 100→10% через {f10:.0f} мс (окно 20 мс; блок {b/SR*1000:.1f} мс)')
                # ступенчатость: нет ли пропуска wet во время и после шага (wet не падает ниже 0.9 после достижения)
                post = W[i3 + int(np.argmax(W[i3:i3 + 400] / A >= 0.9)):np.searchsorted(tW, 5.9)] / A
                verdict(f'{name} E no dip after step b{b}', post.min() >= 0.9, f'min wet {post.min():.3f} после 90% до 5.9 с')

# --- F: задержка (импульс) ------------------------------------------------------------------------------------------
if not ONLY or ONLY == 'latency':
    print('\n== latency (импульс 0.5 FS в t=2.0 с, 4 с)')
    imp = np.zeros(int(SR * 4), np.float32); imp[2 * SR] = 0.5; write_wav(os.path.join(work, 'imp.wav'), imp)
    combos = [('pitchSec off, wow off', dict(pitchSecOn=0, wowOn=0, wowMix=100, wowPedal=0)),
              ('pitchSec on, wow off', dict(pitchSecOn=1, wowOn=0, wowMix=100, wowPedal=0)),
              ('wow on, mix 0', dict(pitchSecOn=1, wowOn=1, wowMix=0, wowPedal=0)),
              ('wow on, mix 100, pedal 0 (пятка)', dict(pitchSecOn=1, wowOn=1, wowMix=100, wowPedal=0)),
              ('wow on, mix 50, pedal 0', dict(pitchSecOn=1, wowOn=1, wowMix=50, wowPedal=0)),
              ('wow on (pitchSec off)', dict(pitchSecOn=0, wowOn=1, wowMix=100, wowPedal=0))]
    for lab, p in combos:
        for b in (64, 512, 4096):
            out = os.path.join(work, f'lat_b{b}.wav')
            cmd = [RENDER, '--in', os.path.join(work, 'imp.wav'), '--out', out, '--block', str(b), '--all-off', '--quiet', '--print-latency'] + sum([['--set', f'{k}={v}'] for k, v in p.items()], [])
            r = subprocess.run(cmd, capture_output=True, text=True); assert r.returncode == 0, r.stderr
            lat = int([l.split('\t')[1] for l in r.stdout.splitlines() if l.startswith('latency_samples')][0])
            yl, _ = read_wav(out); os.remove(out); pk = int(np.argmax(np.abs(yl))) - 2 * SR
            verdict(f'F latency [{lab}] b{b}', abs(pk - lat) <= 1 or (lat == 0 and pk == 0), f'сообщено {lat}, пик импульса через {pk} отсчётов, амплитуда {yl[pk + 2*SR]:.3f}')
    # нулевой тест Mix 0: выход == вход со сдвигом
    out = os.path.join(work, 'null.wav'); xs = x
    r = subprocess.run([RENDER, '--in', in_wav, '--out', out, '--block', '512', '--all-off', '--quiet', '--print-latency', '--set', 'pitchSecOn=1', '--set', 'wowOn=1', '--set', 'wowMix=0'], capture_output=True, text=True)
    lat = int([l.split('\t')[1] for l in r.stdout.splitlines() if l.startswith('latency_samples')][0])
    yl, _ = read_wav(out); os.remove(out); k0 = 4800; d = np.max(np.abs(yl[lat + k0:len(xs)] - xs[k0:len(xs) - lat]))  # первые 100 мс — стартовый fade-in стадии (10 мс) и reset
    verdict('F null mix=0: y[n+L] == x[n]', d <= 1e-6, f'L={lat}, max|diff| {d:.2e}')

# --- G: педаль до перегруза ------------------------------------------------------------------------------------------
if not ONLY or ONLY == 'chain_order':
    print('\n== chain order (Fifth +7 st, Pedal 100, Mix 50, OD drive 8): комбинационная составляющая f_wet - f_dry')
    fw = F0 * 2 ** (7 / 12); fi = fw - F0
    specs = {}
    for od in (0, 1):
        out = os.path.join(work, f'chain_od{od}.wav')
        cmd = [RENDER, '--in', in_wav, '--out', out, '--block', '512', '--all-off', '--quiet', '--set', 'pitchSecOn=1', '--set', 'wowOn=1', '--set', 'wowMode=4',
               '--set', 'wowPedal=100', '--set', 'wowMix=50', '--set', f'preFxSecOn={od}', '--set', f'odOn={od}', '--set', 'odDrive=8', '--set', 'odLevel=4']
        subprocess.run(cmd, check=True, capture_output=True)
        yl, _ = read_wav(out); os.remove(out); seg = yl[int(1 * SR):int(7 * SR)] * np.hanning(6 * SR)
        S = np.abs(np.fft.rfft(seg)) / (6 * SR / 4); fr = np.fft.rfftfreq(6 * SR, 1 / SR)
        def lvl(f): m = (fr > f - 3) & (fr < f + 3); return 20 * np.log10(max(S[m].max(), 1e-12) / A)
        specs[od] = (lvl(fi), lvl(fw), lvl(F0))
        print(f'   OD={od}: f_diff {fi:.1f} Гц {lvl(fi):.1f} dB, f_wet {fw:.1f} Гц {lvl(fw):.1f} dB, f_dry 200 Гц {lvl(F0):.1f} dB (re A)')
    verdict('G chain: OD after WOW (IMD at f_wet-f_dry appears only with OD)', specs[1][0] - specs[0][0] >= 20, f'IMD {specs[0][0]:.1f} dB (OD off) → {specs[1][0]:.1f} dB (OD on), разница {specs[1][0]-specs[0][0]:.1f} dB (порог 20)')

# --- oversize блок: prepare 512, process 4096/8192 ------------------------------------------------------------------
if not ONLY or ONLY == 'oversize':
    print('\n== oversize: prepareToPlay(512), processBlock 4096/8192 (хост превышает заявленный максимум)')
    sc = SC.get('pedal_tri150') or dict(kind='pedal', pedal=[(0, 0, True)] + tri(1.0, 7.0, 0.150, 0, 100), mix=100)
    for b in (4096, 8192):
        yl, yr, lat = render('oversize', b, sc, in_wav, tag='_prep512', prepare=512)
        yn, _, _ = render('oversize', b, sc, in_wav, tag='_prepB', prepare=b)
        d = float(np.max(np.abs(yl[:len(yn)] - yn[:len(yl)])))
        verdict(f'oversize process {b} / prepare 512 == prepare {b}', d <= 1e-6 and np.all(np.isfinite(yl)), f'max|diff| {d:.3e}, finite={bool(np.all(np.isfinite(yl)))}')

bad = [r for r in results if not r[1]]
print(f'\nИТОГО: {len(results) - len(bad)}/{len(results)} PASS, {len(bad)} FAIL')
for n_, _ in bad: print('  FAIL', n_)
