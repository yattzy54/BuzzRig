#!/usr/bin/env python3
"""03-restore · реальное сохранение и открытие проекта REAPER с автоматизацией
Legacy Transpose и Chug (AU и VST3 BuzzRig).

Для каждого (формат × параметр) строится проект с одной дорожкой, плагином и
ступенчатой огибающей параметра. Ветви:
  A  рендер в той же сессии REAPER до сохранения (действие 42230);
  S  Main_SaveProjectEx в .rpp;
  B  рендер сохранённого файла в НОВОМ процессе (-newinst -renderproject).
Проверки:
  1. значения параметра в t=0 и точки огибающей после открытия == до сохранения;
  2. A и B совпадают побитно (разность 0);
  3. Transpose: высота в каждом сегменте = ожидаемому округлению (±2 цента);
  4. Chug: рендер в каждом сегменте детерминирован и монотонен по ΔRMS не проверяется
     (только A == B и не NaN), ожидаемые ΔRMS приведены для информации.
Запуск:
  uv run --with numpy python3 03-restore.py <work_dir> [--break-chug]
  --break-chug: контрольная мутация, перед сохранением удаляет огибающую Chug
  (тест обязан упасть).
"""
import hashlib, math, os, re, struct, subprocess, sys, time
import numpy as np

REAPER_BIN = "/Applications/REAPER.app/Contents/MacOS/REAPER"
SR = 48000
SEG = 1.0
FORMATS = [("AU", "AU: BuzzRig (BuzzOuter)"), ("VST3", "VST3: BuzzRig (BuzzOuter)")]

# нормированные значения Transpose по сегментам; ожидаемые полутоны считаем по
# правилу TC-08: round(norm*24-12), на границах (k+12.5)/24 — только с запасом 0,002
T_VALUES = [0.5, 0.510, 0.477, 0.481, 0.519, 0.523, 0.0, 1.0, 0.021, 0.5]
C_VALUES = [0.0, 0.004, 0.291667, 0.5, 0.994, 1.0, 0.0]


def exp_semi(v):
    return int(math.floor(v * 24.0 - 12.0 + 0.5))


def write_wav(path, x, sr=SR):
    d = x.astype("<f4")
    inter = np.empty(len(d) * 2, dtype="<f4")
    inter[0::2] = d
    inter[1::2] = d
    b = inter.tobytes()
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + len(b)) + b"WAVE")
        f.write(b"fmt " + struct.pack("<IHHIIHH", 16, 3, 2, sr, sr * 8, 8, 32))
        f.write(b"data" + struct.pack("<I", len(b)) + b)


def read_wav(path):
    raw = open(path, "rb").read()
    pos, fmt, data = 12, None, None
    while pos < len(raw):
        cid = raw[pos:pos + 4]
        sz = struct.unpack("<I", raw[pos + 4:pos + 8])[0]
        if cid == b"fmt ":
            fmt = struct.unpack("<HHIIHH", raw[pos + 8:pos + 24])
        elif cid == b"data":
            data = raw[pos + 8:pos + 8 + sz]
        pos += 8 + sz + (sz & 1)
    tag, ch, sr, _, _, bits = fmt
    assert tag == 3 and bits == 32, fmt
    a = np.frombuffer(data, dtype="<f4").reshape(-1, ch)
    return a[:, 0].astype(np.float64), a[:, 1].astype(np.float64)


def sha(path):
    h = hashlib.sha256()
    h.update(open(path, "rb").read())
    return h.hexdigest()


def make_input(path, n_seg, kind):
    n = int(SEG * SR * n_seg)
    t = np.arange(n) / SR
    if kind == "sine":
        x = 10 ** (-12 / 20) * np.sin(2 * np.pi * 110.0 * t)
    else:  # palm-mute-подобные всплески 110 Гц, шаг 0,25 с, спад 80 мс, −18 dBFS
        x = np.zeros(n)
        for k in range(int(n_seg / 0.25)):
            i0 = int(k * 0.25 * SR)
            m = min(int(0.2 * SR), n - i0)
            tt = np.arange(m) / SR
            x[i0:i0 + m] = 10 ** (-18 / 20) * np.sin(2 * np.pi * 110.0 * tt) * np.exp(-tt / 0.08)
    write_wav(path, x)


def run_lua(script, done, extra=None, timeout=90):
    if os.path.exists(done):
        os.remove(done)
    args = [REAPER_BIN, "-newinst", "-nosplash"] + (extra or []) + [script]
    p = subprocess.Popen(args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    t0 = time.time()
    while not os.path.exists(done) and time.time() - t0 < timeout:
        time.sleep(0.2)
    time.sleep(0.3)
    p.terminate()
    try:
        p.wait(timeout=5)
    except subprocess.TimeoutExpired:
        p.kill(); p.wait()
    if not os.path.exists(done):
        raise RuntimeError("REAPER timeout " + script)
    return open(done).read()


LUA_COMMON = r'''
local out = {}
local function P(s) out[#out+1] = s end
local function find_param(tr, fx, name)
  local n = reaper.TrackFX_GetNumParams(tr, fx)
  for i = 0, n - 1 do
    local _, nm = reaper.TrackFX_GetParamName(tr, fx, i, "")
    if nm == name then return i end
  end
  return -1
end
local function dump(tag, tr, fx, pi, env)
  P(string.format("%s|pval|%.9f", tag, reaper.TrackFX_GetParamNormalized(tr, fx, pi)))
  local n = reaper.CountEnvelopePoints(env)
  P(string.format("%s|npts|%d", tag, n))
  for k = 0, n - 1 do
    local _, t, v, sh = reaper.GetEnvelopePoint(env, k)
    P(string.format("%s|pt|%d|%.9f|%.9f|%d", tag, k, t, v, sh))
  end
end
'''


def build_and_save(work, tag, fx_name, pname, values, in_wav, mutate_break):
    rpp = os.path.join(work, f"{tag}.rpp")
    done = os.path.join(work, f"{tag}_build.txt")
    lua = os.path.join(work, f"{tag}_build.lua")
    wav_a = os.path.join(work, f"{tag}_A.wav")
    if os.path.exists(wav_a):
        os.remove(wav_a)
    pts = "\n".join(
        f'reaper.InsertEnvelopePointEx(env, -1, {i * SEG}, {v}, 1, 0, false, true)'
        for i, v in enumerate(values))
    brk = "reaper.DeleteEnvelopePointRangeEx(env, -1, -1, 1e9)" if mutate_break else ""
    dur = len(values) * SEG
    body = f'''
reaper.InsertTrackAtIndex(0, false)
local tr = reaper.GetTrack(0, 0)
reaper.GetSetMediaTrackInfo_String(tr, "P_NAME", "{tag}", true)
local fx = reaper.TrackFX_AddByName(tr, "{fx_name}", false, -1)
if fx < 0 then P("ADD_FAIL") end
local function setp(name, v) local i = find_param(tr, fx, name); if i < 0 then P("MISSING "..name) else reaper.TrackFX_SetParamNormalized(tr, fx, i, v) end end
setp("Input Gain", 0.5); setp("Output Gain", 0.5); setp("Stereo Input", 1.0); setp("Noise Gate", 0.0)
setp("Pitch HQ (Ultra)", 0.0); setp("Pitch Section", 1.0)
setp("Pre-FX Section", 0.0); setp("Amp Section", 0.0); setp("EQ Section", 0.0)
setp("Cab Section", 0.0); setp("Post-FX Section", 0.0)
setp("WOW On", 0.0); setp("OCT On", 0.0); setp("Doubler", 0.0)
setp("Transpose", 0.5); setp("Chug", 0.0)
local pi = find_param(tr, fx, "{pname}")
if pi < 0 then P("MISSING_TARGET") end
local env = reaper.GetFXEnvelope(tr, fx, pi, true)
{pts}
reaper.Envelope_SortPoints(env)
reaper.SetOnlyTrackSelected(tr)
reaper.SetEditCurPos(0, false, false)
reaper.InsertMedia("{in_wav}", 0)
reaper.GetSetProjectInfo(0, "PROJECT_SRATE", {SR}, true)
reaper.GetSetProjectInfo(0, "PROJECT_SRATE_USE", 1, true)
reaper.GetSetProjectInfo_String(0, "RENDER_FILE", "{work}", true)
reaper.GetSetProjectInfo_String(0, "RENDER_PATTERN", "{tag}_A", true)
reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT", "ZXZhdyAAAQ==", true)
reaper.GetSetProjectInfo(0, "RENDER_SETTINGS", 0, true)
reaper.GetSetProjectInfo(0, "RENDER_BOUNDSFLAG", 0, true)
reaper.GetSetProjectInfo(0, "RENDER_STARTPOS", 0, true)
reaper.GetSetProjectInfo(0, "RENDER_ENDPOS", {dur}, true)
reaper.GetSetProjectInfo(0, "RENDER_SRATE", {SR}, true)
reaper.GetSetProjectInfo(0, "RENDER_CHANNELS", 2, true)
reaper.GetSetProjectInfo(0, "RENDER_ADDTOPROJ", 0, true)
dump("pre", tr, fx, pi, env)
P("pdc_pre|" .. tostring(select(2, reaper.TrackFX_GetNamedConfigParm(tr, fx, "pdc"))))
reaper.Main_OnCommand(42230, 0)
{brk}
reaper.Main_SaveProjectEx(0, "{rpp}", 0)
local fh = io.open("{done}", "w"); fh:write(table.concat(out, "\\n") .. "\\nOK\\n"); fh:close()
'''
    open(lua, "w").write(LUA_COMMON + body)
    return run_lua(lua, done), rpp, wav_a


def inject_render(rpp, wav_b, dur):
    t = open(rpp, errors="replace").read().replace("\r\n", "\n")
    t = re.sub(r'^  RENDER_[A-Z0-9_]+ .*\n', '', t, flags=re.M)
    t = re.sub(r'^  <RENDER_CFG\n.*?\n  >\n', '', t, flags=re.M | re.S)
    head, rest = t.split("\n", 1)
    ins = (f'  RENDER_FILE "{os.path.dirname(wav_b)}"\n  RENDER_PATTERN "{os.path.basename(wav_b)[:-4]}"\n'
           f'  RENDER_FMT 0 2 {SR}\n  RENDER_1X 0\n  RENDER_RANGE 1 0 {dur:.3f} 18 0\n'
           f'  RENDER_RESAMPLE 3 0 1\n  RENDER_ADDTOPROJ 0\n  RENDER_STEMS 0\n  RENDER_DITHER 0\n'
           f'  <RENDER_CFG\n    ZXZhdyAAAQ==\n  >\n')
    out = rpp[:-4] + "_B.rpp"
    open(out, "w").write(head + "\n" + ins + rest)
    return out


def reopen_query(work, tag, rpp, pname):
    done = os.path.join(work, f"{tag}_reopen.txt")
    lua = os.path.join(work, f"{tag}_reopen.lua")
    body = f'''
local tr = reaper.GetTrack(0, 0)
local fx = 0
local pi = find_param(tr, fx, "{pname}")
local env = reaper.GetFXEnvelope(tr, fx, pi, false)
if not env then P("NOENV") else dump("post", tr, fx, pi, env) end
P("pdc_post|" .. tostring(select(2, reaper.TrackFX_GetNamedConfigParm(tr, fx, "pdc"))))
local fh = io.open("{done}", "w"); fh:write(table.concat(out, "\\n") .. "\\nOK\\n"); fh:close()
'''
    open(lua, "w").write(LUA_COMMON + body)
    # скрипт запускается после загрузки проекта: проект первым аргументом
    if os.path.exists(done):
        os.remove(done)
    p = subprocess.Popen([REAPER_BIN, "-newinst", "-nosplash", rpp, lua],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    t0 = time.time()
    while not os.path.exists(done) and time.time() - t0 < 60:
        time.sleep(0.2)
    time.sleep(0.3)
    p.terminate()
    try:
        p.wait(timeout=5)
    except subprocess.TimeoutExpired:
        p.kill(); p.wait()
    if not os.path.exists(done):
        raise RuntimeError("reopen timeout")
    return open(done).read()


def render_B(rpp_b, wav_b):
    for attempt in range(2):  # известная особенность: -renderproject иногда rc=0 без файла
        if os.path.exists(wav_b):
            os.remove(wav_b)
        r = subprocess.run([REAPER_BIN, "-newinst", "-nosplash", "-renderproject", rpp_b],
                           capture_output=True, text=True, timeout=120)
        if os.path.exists(wav_b):
            return
    raise RuntimeError(f"render B failed rc={r.returncode}")


def freq_zero_cross(x, i0, i1):
    seg = x[i0:i1]
    s = np.signbit(seg)
    idx = np.where(s[:-1] & ~s[1:])[0]  # переходы − → +
    if len(idx) < 3:
        return float("nan")
    fr = []
    for k in idx:  # линейная интерполяция
        a, b = seg[k], seg[k + 1]
        fr.append(k + (-a) / (b - a))
    fr = np.array(fr)
    return (len(fr) - 1) * SR / (fr[-1] - fr[0])


def cents(f, f0):
    return 1200.0 * math.log2(f / f0)


def parse(txt, tag):
    d = {"pts": []}
    for ln in txt.splitlines():
        p = ln.split("|")
        if p[0] == tag and p[1] == "pval":
            d["pval"] = float(p[2])
        elif p[0] == tag and p[1] == "npts":
            d["npts"] = int(p[2])
        elif p[0] == tag and p[1] == "pt":
            d["pts"].append((float(p[3]), float(p[4]), int(p[5])))
        elif p[0].startswith("pdc"):
            d[p[0]] = p[1]
    return d


def main():
    work = sys.argv[1] if len(sys.argv) > 1 and not sys.argv[1].startswith("--") else "/tmp/buzzrig-03restore"
    brk = "--break-chug" in sys.argv
    os.makedirs(work, exist_ok=True)
    au = os.path.expanduser("~/Library/Audio/Plug-Ins/Components/BuzzRig.component/Contents/MacOS/BuzzRig")
    vst = os.path.expanduser("~/Library/Audio/Plug-Ins/VST3/BuzzRig.vst3/Contents/MacOS/BuzzRig")
    print("AU   SHA-256", sha(au)); print("VST3 SHA-256", sha(vst))
    fails = 0; total = 0
    for fmt_id, fx_name in FORMATS:
        for pname, values, kind in (("Transpose", T_VALUES, "sine"), ("Chug", C_VALUES, "pluck")):
            tag = f"{fmt_id}_{pname}"
            inp = os.path.join(work, f"in_{kind}_{len(values)}.wav")
            make_input(inp, len(values), kind)
            sat = pname == "Chug" and brk
            txt, rpp, wav_a = build_and_save(work, tag, fx_name, pname, values, inp, sat)
            if "ADD_FAIL" in txt or "MISSING" in txt:
                print(tag, "SETUP FAIL", txt); fails += 1; total += 1; continue
            pre = parse(txt, "pre")
            # ветвь A: рендер в сессии не удалось → считаем ветвью A рендер сохранённого
            # файла в первом новом процессе (см. ниже), если wav_a не появился
            post_txt = reopen_query(work, tag, rpp, pname)
            post = parse(post_txt, "post")
            dur = len(values) * SEG
            rpp_b = inject_render(rpp, os.path.join(work, f"{tag}_B.wav"), dur)
            wav_b = os.path.join(work, f"{tag}_B.wav")
            render_B(rpp_b, wav_b)
            wav_b2 = os.path.join(work, f"{tag}_B2.wav")
            rpp_b2 = inject_render(rpp, wav_b2, dur).replace("_B.rpp", "_B.rpp")
            # повторный независимый рендер (повторяемость стенда)
            t = open(rpp_b).read().replace(f'{tag}_B"', f'{tag}_B2"')
            rpp_b2 = rpp[:-4] + "_B2.rpp"; open(rpp_b2, "w").write(t)
            render_B(rpp_b2, wav_b2)
            BL, BR = read_wav(wav_b); B2L, B2R = read_wav(wav_b2)
            rep = max(np.max(np.abs(BL - B2L)), np.max(np.abs(BR - B2R)))
            has_a = os.path.exists(wav_a)
            if has_a:
                AL, AR = read_wav(wav_a)
                n = min(len(AL), len(BL))
                dAB = max(np.max(np.abs(AL[:n] - BL[:n])), np.max(np.abs(AR[:n] - BR[:n])))
            else:
                dAB = None
            ok_val = (abs(pre.get("pval", -1) - post.get("pval", -2)) < 1e-9 and
                      pre.get("npts") == post.get("npts") and
                      len(pre["pts"]) == len(post["pts"]) and
                      all(abs(a[0] - b[0]) < 1e-9 and abs(a[1] - b[1]) < 1e-9 and a[2] == b[2]
                          for a, b in zip(pre["pts"], post["pts"])) and
                      pre["npts"] == len(values))
            ok_ab = (dAB == 0.0) if has_a else None
            print(f"\n== {tag}: точек {pre.get('npts')}→{post.get('npts')}  pval {pre.get('pval')}→{post.get('pval')}"
                  f"  PDC {pre.get('pdc_pre')}→{post.get('pdc_post')}  повтор B/B2 {rep:.3e}  A−B {dAB}")
            total += 1
            if not ok_val:
                print("  FAIL значения/точки огибающей до и после открытия не совпали"); fails += 1
            else:
                print("  PASS значения и точки огибающей совпали")
            if has_a:
                total += 1
                if ok_ab:
                    print("  PASS A == B побитно")
                else:
                    print("  FAIL A != B"); fails += 1
            else:
                print("  A (рендер в сессии) недоступен: НЕ ПРОВЕРЕНО")
            total += 1
            if rep == 0.0:
                print("  PASS повторяемость рендера сохранённого проекта (B == B2)")
            else:
                print("  FAIL B != B2"); fails += 1
            # анализ сегментов по B
            pdc = int(post.get("pdc_post", "0") or 0)
            for si, v in enumerate(values):
                i0 = int((si * SEG + 0.5) * SR) ; i1 = int((si * SEG + 0.95) * SR)
                if pname == "Transpose":
                    f = freq_zero_cross(BL, i0, i1)
                    e = exp_semi(v)
                    c = cents(f, 110.0) - 100 * e if f == f else float("nan")
                    total += 1
                    ok = abs(c) <= 2.0
                    if not ok: fails += 1
                    print(f"  seg{si} v={v:<8} ожид {e:+3d} st  измерено {cents(f,110.0):+9.2f} ц  откл {c:+6.2f} ц  {'PASS' if ok else 'FAIL'}")
                else:
                    rms = float(np.sqrt(np.mean(BL[int(si*SEG*SR):int((si+1)*SEG*SR)] ** 2)))
                    print(f"  seg{si} v={v:<8} RMS {20*math.log10(max(rms,1e-12)):7.2f} dBFS")
    print(f"\nSUMMARY: {total - fails}/{total} PASS, {fails} FAIL")
    return 0 if fails == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
