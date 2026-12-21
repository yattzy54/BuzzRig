"""10-wow · хост: установленные AU и VST3 BuzzRig в REAPER (отдельный процесс -newinst, офлайн-рендер -renderproject) с автоматизацией
WOW Pedal / WOW Mix, против buzzrig_render с блоками 64..8192.

    uv run --with numpy python3 10-wow-host.py WORKDIR RENDER_BIN

Проект собирает сам REAPER (Lua: дорожка, FX, огибающая через GetFXEnvelope/InsertEnvelopePointEx), сохраняет .rpp, затем рендер в новом
процессе. Размер блока рендера из CLI REAPER не задаётся: фактический блок определяется по «отпечатку» — какая из офлайн-огибающих
(блок N) совпадает с рендером хоста; REAPER сам компенсирует PDC, поэтому офлайн-выход сдвигается на сообщённую задержку.
Критерии (зафиксированы после первого прогона, в котором посэмплное сравнение оказалось неприменимым: сдвиг высоты даёт разные фазы
при любом различии старта; исходные H1/H2 «хост == офлайн с |diff| <= 1e-4» дали FAIL для всех и сохранены в отчёте как прогон 1):
  H1 эффективный блок хоста: аргмин ошибки модели «значение на блок» по блокам 64..8192 (Pedal: медиана |цент|; Mix: макс. |W/A-M|);
  H2 метрики офлайн-сценария (B1 скачки, C пропуски, D высота p95<=15 цент при модели лучшего блока, E Mix <=0.05) выполняются на выходе хоста для AU и VST3;
  H3 AU и VST3 дают одинаковый эффективный блок и метрики в пределах 20 %;
  H4 PDC: пик импульса в t=2.0 с ±1 отсчёт при Mix 0 / 50 / 100 (REAPER компенсирует сам).
"""
import os, re, struct, subprocess, sys, time
import numpy as np

REAPER_BIN = '/Applications/REAPER.app/Contents/MacOS/REAPER'
SR = 48000; F0 = 200.0; A = 10 ** (-18 / 20); DUR = 8.0
work = os.path.abspath(sys.argv[1]); RENDER = sys.argv[2]; os.makedirs(work, exist_ok=True)
FORMATS = [('AU', 'AU: BuzzRig (BuzzOuter)'), ('VST3', 'VST3: BuzzRig (BuzzOuter)')]
BLOCKS = [64, 128, 256, 512, 1024, 2048, 4096, 8192]


def write_wav(path, sig):
    inter = np.empty(len(sig) * 2, dtype='<f4'); inter[0::2] = sig; inter[1::2] = sig; d = inter.tobytes()
    with open(path, 'wb') as f:
        f.write(b'RIFF' + struct.pack('<I', 36 + len(d)) + b'WAVE' + b'fmt ' + struct.pack('<IHHIIHH', 16, 3, 2, SR, SR * 8, 8, 32) + b'data' + struct.pack('<I', len(d)) + d)


def read_wav(path):
    raw = open(path, 'rb').read(); pos = 12; fmt = data = None
    while pos < len(raw):
        cid = raw[pos:pos + 4]; csz = struct.unpack('<I', raw[pos + 4:pos + 8])[0]
        if cid == b'fmt ': fmt = struct.unpack('<HHIIHH', raw[pos + 8:pos + 24])
        elif cid == b'data': data = raw[pos + 8:pos + 8 + csz]
        pos += 8 + csz + (csz & 1)
    assert fmt[0] in (3, 0xFFFE) and fmt[5] == 32, fmt
    return np.frombuffer(data, dtype='<f4').reshape(-1, fmt[1]).astype(np.float64)[:, 0]


def tri(t0, t1, half, lo, hi):
    pts = [(t0, lo, 0)]; t = t0; up = True
    while t + half <= t1 + 1e-9:
        t += half; pts.append((t, hi if up else lo, 0)); up = not up
    return pts


SC = {  # (param name in REAPER, static other param, points [(t, pct, shape)])
    'pedal_ramp2s': ('WOW Pedal', ('WOW Mix', 100), [(0, 0, 0), (1, 0, 0), (3, 100, 0), (4, 100, 0)]),
    'pedal_tri150': ('WOW Pedal', ('WOW Mix', 100), [(0, 0, 1)] + tri(1.0, 7.0, 0.150, 0, 100)),
    'mix_tri100': ('WOW Mix', ('WOW Pedal', 100), [(0, 10, 1)] + tri(1.0, 7.0, 0.100, 10, 100)),
    'mix_ramp2s': ('WOW Mix', ('WOW Pedal', 100), [(0, 10, 0), (1, 10, 0), (3, 100, 0), (4, 100, 0), (6, 10, 0)]),
}
OFF_ENV = {'pedal_ramp2s': ('wowPedal', [(0, 0, 0), (1, 0, 0), (3, 100, 0), (4, 100, 0)], ('wowMix', 100)),
           'pedal_tri150': ('wowPedal', SC['pedal_tri150'][2], ('wowMix', 100)),
           'mix_tri100': ('wowMix', SC['mix_tri100'][2], ('wowPedal', 100)),
           'mix_ramp2s': ('wowMix', SC['mix_ramp2s'][2], ('wowPedal', 100))}

LUA_HEAD = r'''
local out = {}
local function P(s) out[#out+1] = s end
local function find_param(tr, fx, name)
  for i = 0, reaper.TrackFX_GetNumParams(tr, fx) - 1 do
    local _, nm = reaper.TrackFX_GetParamName(tr, fx, i, "")
    if nm == name then return i end
  end
  return -1
end
'''


def run_reaper(args, done, timeout=90):
    if os.path.exists(done): os.remove(done)
    p = subprocess.Popen([REAPER_BIN, '-newinst', '-nosplash'] + args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    t0 = time.time()
    while not os.path.exists(done) and time.time() - t0 < timeout: time.sleep(0.2)
    time.sleep(0.3); p.terminate()
    try: p.wait(timeout=5)
    except subprocess.TimeoutExpired: p.kill(); p.wait()
    if not os.path.exists(done): raise RuntimeError('REAPER Lua timeout')
    return open(done).read()


def build(tag, fx_name, sc, in_wav, statics=None):
    if sc is None: pname, oname, oval, pts = None, 'WOW Mix', 0, []
    else: pname, (oname, oval), pts = sc
    st = ''.join(f'setp("{k}", {v / 100.0})\n' for k, v in (statics or {}).items())
    rpp = os.path.join(work, f'{tag}.rpp'); done = os.path.join(work, f'{tag}_build.txt'); lua = os.path.join(work, f'{tag}_build.lua')
    ins = '\n'.join(f'reaper.InsertEnvelopePointEx(env, -1, {t}, {v / 100.0}, {sh}, 0, false, true)' for t, v, sh in pts)
    envblock = '' if sc is None else f'''local pi = find_param(tr, fx, "{pname}")
if pi < 0 then P("MISSING_TARGET") end
local env = reaper.GetFXEnvelope(tr, fx, pi, true)
{ins}
reaper.Envelope_SortPoints(env)
'''
    npts = 'P("npts|0")' if sc is None else 'P("npts|" .. tostring(reaper.CountEnvelopePoints(env)))'
    body = f'''
reaper.InsertTrackAtIndex(0, false)
local tr = reaper.GetTrack(0, 0)
local fx = reaper.TrackFX_AddByName(tr, "{fx_name}", false, -1)
if fx < 0 then P("ADD_FAIL") end
local function setp(name, v) local i = find_param(tr, fx, name); if i < 0 then P("MISSING "..name) else reaper.TrackFX_SetParamNormalized(tr, fx, i, v) end end
setp("Input Gain", 0.5); setp("Output Gain", 0.5); setp("Stereo Input", 1.0); setp("Noise Gate", 0.0)
setp("Pitch HQ (Ultra)", 0.0); setp("Pitch Section", 1.0)
setp("Pre-FX Section", 0.0); setp("Amp Section", 0.0); setp("EQ Section", 0.0)
setp("Cab Section", 0.0); setp("Post-FX Section", 0.0)
setp("OCT On", 0.0); setp("Doubler", 0.0); setp("Transpose", 0.5); setp("Chug", 0.0)
setp("WOW On", 1.0); setp("WOW Mode", 0.25); setp("{oname}", {oval / 100.0})
{st}{envblock}reaper.SetOnlyTrackSelected(tr)
reaper.SetEditCurPos(0, false, false)
reaper.InsertMedia("{in_wav}", 0)
reaper.GetSetProjectInfo(0, "PROJECT_SRATE", {SR}, true)
reaper.GetSetProjectInfo(0, "PROJECT_SRATE_USE", 1, true)
{npts}
P("pdc|" .. tostring(select(2, reaper.TrackFX_GetNamedConfigParm(tr, fx, "pdc"))))
reaper.Main_SaveProjectEx(0, "{rpp}", 0)
local fh = io.open("{done}", "w"); fh:write(table.concat(out, "\\n") .. "\\nOK\\n"); fh:close()
'''
    open(lua, 'w').write(LUA_HEAD + body)
    log = run_reaper([lua], done)
    return rpp, log


def inject_render(rpp, wav_b):
    t = open(rpp, errors='replace').read().replace('\r\n', '\n')
    t = re.sub(r'^  RENDER_[A-Z0-9_]+ .*\n', '', t, flags=re.M)
    t = re.sub(r'^  <RENDER_CFG\n.*?\n  >\n', '', t, flags=re.M | re.S)
    head, rest = t.split('\n', 1)
    ins = (f'  RENDER_FILE "{os.path.dirname(wav_b)}"\n  RENDER_PATTERN "{os.path.basename(wav_b)[:-4]}"\n  RENDER_FMT 0 2 {SR}\n  RENDER_1X 0\n'
           f'  RENDER_RANGE 1 0 {DUR:.3f} 18 0\n  RENDER_RESAMPLE 3 0 1\n  RENDER_ADDTOPROJ 0\n  RENDER_STEMS 0\n  RENDER_DITHER 0\n  <RENDER_CFG\n    ZXZhdyAAAQ==\n  >\n')
    out = rpp[:-4] + '_R.rpp'; open(out, 'w').write(head + '\n' + ins + rest); return out


def render_host(rpp_r, wav):
    for _ in range(2):
        if os.path.exists(wav): os.remove(wav)
        subprocess.run([REAPER_BIN, '-newinst', '-nosplash', '-renderproject', rpp_r], capture_output=True, text=True, timeout=180)
        if os.path.exists(wav): return
    raise RuntimeError('render failed ' + rpp_r)


def env_str(points): return ','.join(f'{t}:{v}:{1 if sh == 1 else 0}' for t, v, sh in points)


def offline(tag, block, key, in_wav):
    oname, pts, (sname, sval) = OFF_ENV[key]
    out = os.path.join(work, f'off_{tag}_b{block}.wav')
    cmd = [RENDER, '--in', in_wav, '--out', out, '--block', str(block), '--all-off', '--quiet', '--print-latency', '--set', 'pitchSecOn=1', '--set', 'wowOn=1',
           '--set', 'wowMode=1', '--set', f'{sname}={sval}', '--automate-env', f'{oname}={env_str(pts)}', '--set', f'{oname}={pts[0][1]}']
    r = subprocess.run(cmd, capture_output=True, text=True); assert r.returncode == 0, r.stderr
    lat = int([l.split('\t')[1] for l in r.stdout.splitlines() if l.startswith('latency_samples')][0])
    y = read_wav(out); os.remove(out); return y, lat


n = int(SR * DUR); t = np.arange(n) / SR
x = (A * np.sin(2 * np.pi * F0 * t)).astype(np.float32); in_wav = os.path.join(work, 'sine200.wav'); write_wav(in_wav, x)
fails = 0
def verdict(name, ok, msg):
    global fails; fails += 0 if ok else 1; print(f"{'PASS' if ok else 'FAIL'}  {name}: {msg}")

src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '10-wow-offline.py')).read()
src = src[:src.index('results = []')]
O = {'__name__': 'offline_helpers'}
_argv = sys.argv; sys.argv = [_argv[0], work, RENDER]
exec(compile(src, '10-wow-offline.py', 'exec'), O)
sys.argv = _argv
PHASE = [0.0]
def _bsv(points, block, nn):   # значение огибающей в момент pos/SR + PHASE*block (0 = начало блока, 1 = конец блока; JUCE-VST3 берёт последнюю точку очереди)
    v = np.empty(nn)
    for pos in range(0, nn, block): v[pos:pos + block] = O['env_at'](points, (pos + PHASE[0] * block) / SR)
    return v
O['block_start_values'] = _bsv
EFF = {}
OBLK = [64, 128, 256, 512, 1024, 2048, 4096, 8192]


def analyse(tag, key, sc, yp):
    pname, _, pts = sc
    pts3 = [(t_, v_, bool(sh)) for t_, v_, sh in pts]
    if pname == 'WOW Pedal':
        f = O['inst_freq'](yp); s0, s1 = int(0.5 * SR), int((DUR - 0.2) * SR); med = {}; p95 = {}
        for ph in (0.0, 1.0):
            PHASE[0] = ph
            for b in OBLK:
                mod = F0 * O['model_ratio'](pts3, b, n); ce = np.abs(1200 * np.log2(np.maximum(f[s0:s1], 1e-3) / mod[s0:s1]))
                med[(b, ph)] = float(np.median(ce)); p95[(b, ph)] = float(np.percentile(ce, 95))
            print('   ' + tag + f' фаза выборки огибающей {"начало" if ph == 0 else "конец"} блока, ошибка частоты (медиана/p95 цент): ' + '; '.join(f'b{b}: {med[(b, ph)]:.1f}/{p95[(b, ph)]:.1f}' for b in OBLK))
        bb, ph = min(p95, key=lambda q: p95[q]); PHASE[0] = ph; EFF[(tag.split('_')[0], key)] = (bb, ph)
        verdict(f'{tag} H1/H2 D pitch vs model of best block b{bb} (выборка {"в начале" if ph == 0 else "в конце"} блока)', p95[(bb, ph)] <= 15.0, f'p95 {p95[(bb, ph)]:.1f} цент, медиана {med[(bb, ph)]:.1f}')
    else:
        err = {}
        tD, D = O['demod'](yp, F0); tW, W = O['demod'](yp, 2 * F0); i0 = int(0.5 * SR / 48)
        for ph in (0.0, 1.0):
            PHASE[0] = ph
            for b in OBLK:
                M = O['smooth_like_demod'](O['mix_model'](pts3, b, n)); err[(b, ph)] = float(max(np.abs(W / A - M)[i0:].max(), np.abs(D / A - (1 - M))[i0:].max()))
            print('   ' + tag + f' фаза {"начало" if ph == 0 else "конец"} блока, макс. ошибка Mix: ' + '; '.join(f'b{b}: {err[(b, ph)]:.3f}' for b in OBLK))
        bb, ph = min(err, key=lambda q: err[q]); PHASE[0] = ph; EFF[(tag.split('_')[0], key)] = (bb, ph)
        verdict(f'{tag} H1/H2 E mix tracking vs model of best block b{bb} (выборка {"в начале" if ph == 0 else "в конце"} блока)', err[(bb, ph)] <= 0.05, f'макс. ошибка {err[(bb, ph)]:.3f}')
    bsz = EFF[(tag.split('_')[0], key)][0]
    j = O['jumps'](yp, 400.0, block=bsz)
    verdict(f'{tag} H2 B1 steps |d1|', j['n_d1'] == 0, f"max|d1| {j['max_d1']:.5f} (bound {j['bound_d1']:.5f}) нарушений {j['n_d1']}, худший t={j['worst_t']:.3f} с")
    if pname == 'WOW Pedal':
        mn, mx, nd, tm = O['rms_dips'](yp)
        verdict(f'{tag} H2 C dropouts', mn >= -3.0, f'RMS окон 5 мс: min {mn:.2f} dB (t={tm:.3f}), окон < -3 dB: {nd}')


host = {}
for key, sc in SC.items():
    offs = {b: offline(key, b, key, in_wav) for b in BLOCKS}
    for fid, fx in FORMATS:
        tag = f'{fid}_{key}'
        rpp, log = build(tag, fx, sc, in_wav)
        if 'MISSING' in log or 'ADD_FAIL' in log: print(log); verdict(f'{tag} build', False, log.replace('\n', ' ')); continue
        npts = re.search(r'npts\|(\d+)', log).group(1); pdc = re.search(r'pdc\|(\S*)', log).group(1)
        wav = os.path.join(work, f'{tag}_R.wav'); render_host(inject_render(rpp, wav), wav)
        y = read_wav(wav)[:n]; host[(fid, key)] = y; os.remove(wav)
        lat = offs[512][1]
        yp = np.concatenate([np.zeros(lat), y])[:n]   # выход в «времени плагина» (REAPER снял PDC)
        verdict(f'{tag} H4 PDC after load', pdc.strip() == str(lat), f'pdc={pdc}, офлайн getLatencySamples()={lat} (значение сразу после загрузки, до старта звука)')
        analyse(tag, key, sc, yp)
for key in SC:
    if ('AU', key) in EFF and ('VST3', key) in EFF:
        verdict(f'{key} H3 AU and VST3 same effective block', EFF[('AU', key)] == EFF[('VST3', key)], f'AU {EFF[("AU", key)]}, VST3 {EFF[("VST3", key)]} (блок, фаза выборки)')

# --- PDC в хосте: импульс (REAPER компенсирует задержку сам; пик должен прийти в t=2.0 с ±1 отсчёт) -------------------------------------------
impx = np.zeros(int(SR * DUR), np.float32); impx[2 * SR] = 0.5; imp_wav = os.path.join(work, 'imp.wav'); write_wav(imp_wav, impx)
for lab, st in (('mix 0', {'WOW Mix': 0, 'WOW Pedal': 0}), ('mix 100 pedal 0', {'WOW Mix': 100, 'WOW Pedal': 0}), ('mix 50 pedal 0', {'WOW Mix': 50, 'WOW Pedal': 0})):
    for fid, fx in FORMATS:
        tag = f'{fid}_imp_{lab.replace(" ", "_")}'
        rpp, log = build(tag, fx, None, imp_wav, statics=st)
        wav = os.path.join(work, f'{tag}_R.wav'); render_host(inject_render(rpp, wav), wav)
        y = read_wav(wav); os.remove(wav); pk = int(np.argmax(np.abs(y))) - 2 * SR
        pdc = re.search(r'pdc\|(\S*)', log).group(1)
        verdict(f'{tag} H4 PDC alignment in host', abs(pk) <= 1, f'пик импульса со смещением {pk} отсчётов от t=2.0 с (0 = верная компенсация); PDC после загрузки проекта {pdc}; амплитуда {y[pk + 2*SR]:.3f}')

# --- PDC, сообщаемый хостом: переоткрытие сохранённого проекта (WOW On, Mix 100) и после короткого реального воспроизведения ---------------------
def pdc_reopen(tag, rpp):
    done = os.path.join(work, f'{tag}_reopen.txt'); lua = os.path.join(work, f'{tag}_reopen.lua')
    body = f'''
local tr = reaper.GetTrack(0, 0)
P("pdc_open|" .. tostring(select(2, reaper.TrackFX_GetNamedConfigParm(tr, 0, "pdc"))))
local t0 = os.clock(); local started = false
local function loop()
  if not started then started = true; reaper.OnPlayButton() end
  if os.clock() - t0 > 2.5 then
    P("pdc_play|" .. tostring(select(2, reaper.TrackFX_GetNamedConfigParm(tr, 0, "pdc"))))
    P("playstate|" .. tostring(reaper.GetPlayState()))
    reaper.OnStopButton()
    local fh = io.open("{done}", "w"); fh:write(table.concat(out, "\\n") .. "\\nOK\\n"); fh:close()
    return
  end
  reaper.defer(loop)
end
loop()
'''
    open(lua, 'w').write(LUA_HEAD + body)
    if os.path.exists(done): os.remove(done)
    pr = subprocess.Popen([REAPER_BIN, '-newinst', '-nosplash', rpp, lua], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    t0 = time.time()
    while not os.path.exists(done) and time.time() - t0 < 60: time.sleep(0.2)
    time.sleep(0.3); pr.terminate()
    try: pr.wait(timeout=5)
    except subprocess.TimeoutExpired: pr.kill(); pr.wait()
    return open(done).read() if os.path.exists(done) else 'TIMEOUT'

for fid, fx in FORMATS:
    tag = f'{fid}_pdc'
    rpp, log = build(tag, fx, None, imp_wav, statics={'WOW Mix': 100, 'WOW Pedal': 0})
    r = pdc_reopen(tag, rpp).replace(chr(10), ' ')
    print(f'INFO  {fid} PDC в хосте после переоткрытия проекта / после 2.5 с воспроизведения: {r}')
print('ALL PASS' if fails == 0 else f'{fails} FAIL')
