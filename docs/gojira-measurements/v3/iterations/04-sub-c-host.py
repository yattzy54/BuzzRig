"""04-sub-c-host · host checks of the installed BuzzRig (AU, VST3) and BuzzRig Chug satellite (AU, VST3) in REAPER.

    /private/tmp/claude-501/s/848226852054/scratchpad/venv/bin/python 04-sub-c-host.py WORKDIR [H1 H2 H3 H4 H5 H6]
    (or: uv run --offline --with numpy python3 04-sub-c-host.py WORKDIR)

Method as in 01-host.py / 08-key-host-host.py: a separate `REAPER -newinst -nosplash` process (the user's main REAPER is
never touched, no MCP), the template project is written by REAPER itself (Lua), the render projects are text .rpp files
rendered with `-renderproject` (offline, full speed). Real-time playback on the audio device is NOT used; missed
real-time deadlines (xruns) are therefore NOT measured anywhere in this script.

Common configuration "all off + Chug": BuzzRig: Stereo Input on, Pitch/Pre-FX/Amp/EQ/Cab/Post-FX sections off, WOW/OCT/OD/DRT/
Phaser/Chorus/Delay/Reverb/Doubler off, Noise Gate -96 dB, transpose 0, Chug Engine = Advanced (chugAdv_engine=1),
Chug 50 %, other chugAdv_* default (the same set as buzzrig_render --all-off). Satellite: defaults (Chug 50 %).

Limits (fixed BEFORE the first run, not tuned afterwards):
  H1 save/restore, per format x plug-in (BuzzRig, satellite):
     BuzzRig: engine Advanced, chug 63, low_cut 120, focus_freq 200, out_trim -3.5, mode Wide, sub_mix 70, input gain +6 dB;
     satellite: the same without engine and input gain. Project saved, reopened in a NEW REAPER process, re-saved.
     a) every parameter value (normalized, all non-MIDI-CC parameters) after reopen == before save, |diff| <= 1e-6
     b) audio: render inside the live instance before saving (R0), render of the saved project (R1) and render of the
        reopened+re-saved project (R2) are equal, max |diff| <= 1e-6 (expected bit-exact), same length (+-2 samples),
        output peak > 0.05 (the case is not silent); BuzzRig only, info: |R1 - offline buzzrig_render| (no threshold)
     c) AddByName finds the plug-in (scan) and the PDC reported after reopen + 0.8 s is 116 (BuzzRig Advanced) / 58 (satellite)
  H2 PDC in the host graph (DUT track + dry parallel track with the same item, both to master), per format, 48 kHz and 96 kHz:
     expected reported PDC (TrackFX "pdc" after reopen + 0.8 s): BuzzRig Legacy 58 / 115, BuzzRig Advanced 116 / 230,
     satellite 58 / 115 (48 / 96 kHz)
     a) bypass (chugAdv_bypass=1): master == 2 * input, max |diff| <= 1e-6 (exact alignment of the delayed dry by the host PDC)
     b) BuzzRig Legacy (engine 0, Chug 0): every impulse peak of the master within +-1 sample of the input impulse
        position, amplitude >= 0.9 (= 1.8 * 0.5)
     c) Chug 50 % (BuzzRig Advanced and satellite), DI clip (48 kHz) / synthetic chug-like signal (96 kHz, the DI is 48 kHz only):
        master == dry + offline reference (buzzrig_render --compensate-latency, block 512, same values): best lag in -3..+3
        is within +-1 and max |diff| at lag 0 <= 1e-4 (the satellite is compared with the BuzzRig reference: both shells run
        the same module, which H4 checks separately)
  H3 automation of chugAdv_sub_mix, envelope 0 -> 100 -> 0 % linear over 8 s (REAPER parameter envelope), AU and VST3:
     DI clip 8 s. D = max |y[n]-y[n-1]|. Offline reference: buzzrig_render --automate-env chugAdv_sub_mix=0:0,4:100,8:0,
     block 512. Static host renders sub 0 % and 100 % give the natural step of the signal.
     a) D_host_auto <= 1.25 * max(D_ref_auto, D_host_static0, D_host_static100), output finite
     b) max |host_auto - ref_auto| <= 0.02 * peak(ref_auto) (the envelope really acts: max |auto - static0| > 1e-3, else
        INCONCLUSIVE)
  H4 two live instances in one project (BuzzRig Advanced Chug 50 % + satellite Chug 50 %, same input, the satellite
     track with inverted polarity, both to master): max |master| <= 1e-6 after the host PDC alignment, AU and VST3
     (Sub 0 % is the case of record, Sub 50 % and 100 % use the same criterion). The output of BuzzRig alone must have
     peak > 0.05. Info: alignment-free comparison of two single-track renders.
  H5 "10 minutes": offline render of 600 s (DI looped) through Advanced Sub 100 %, 48 kHz, AU and VST3 x BuzzRig and
     satellite: process exit code 0, file length == 600 s (+-1 sample), no NaN/Inf, max |y| < 8, REAPER RSS sampled every
     2 s: median of the last 10 % of samples - median of the 20..30 % part of the run <= 40 MB.
     The block size of the offline render is chosen by REAPER and is not controllable from the command line (not set).
     Missed real-time deadlines are not measured.
  Diagnostics added AFTER the first run (labelled INFO, no pass/fail, they do not replace the limits above): the first run
     showed that the satellite differs from BuzzRig for Sub > 0 (H3b satellite, H4 Sub 50/100) while Sub 0 is bit-exact. Hypothesis
     under test: the sub voice is not shift-invariant (BuzzRig feeds the module with the input delayed by the 58-sample pitch
     latency, the satellite with the undelayed input). INFO check: satellite fed with the input delayed by 58 samples vs BuzzRig,
     lag scan -130..+130 samples, max |diff| at the best lag.
  H6 chugAdv_bypass in the host: static bypass is part of H2a (output == delayed dry); additionally a step envelope
     bypass 0 -> 1 at 4 s: t < 3.9 s equals the static Advanced render, 4.5 s .. end equals the input, both <= 1e-6, no NaN.
"""
import os
import re
import struct
import subprocess
import sys
import time
import numpy as np

REAPER_BIN = "/Applications/REAPER.app/Contents/MacOS/REAPER"
SCRATCH = "/private/tmp/claude-501/s/848226852054/scratchpad"
REF_RENDER = f"{SCRATCH}/wt-int/build/buzzrig_render"
# local DI (not in git); run from the repository root or set DI_WAV to the absolute path of DI_A01.wav
DI_WAV = os.path.abspath(os.environ.get("DI_WAV", "docs/archive/v2/ab-verification/work/in/DI_A01.wav"))
FORMATS = ["AU", "VST3"]
FXNAME = {("BR", "AU"): "AU: BuzzRig (BuzzOuter)", ("BR", "VST3"): "VST3: BuzzRig (BuzzOuter)",
          ("SAT", "AU"): "AU: BuzzRig Chug (BuzzOuter)", ("SAT", "VST3"): "VST3: BuzzRig Chug (BuzzOuter)"}
CLIP_START, CLIP_SEC = 5.0, 8.0
RESULTS = []


def verdict(name, ok, detail):
    RESULTS.append((name, ok))
    print(f"{'PASS' if ok is True else ('INCONCLUSIVE' if ok is None else 'FAIL')}  {name}  [{detail}]", flush=True)


# ---------------------------------------------------------------- wav
def write_wav(path, L, R, sr):
    inter = np.empty(len(L) * 2, dtype="<f4"); inter[0::2] = L; inter[1::2] = R
    d = inter.tobytes()
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + len(d)) + b"WAVE" + b"fmt " + struct.pack("<IHHIIHH", 16, 3, 2, sr, sr * 8, 8, 32)
                + b"data" + struct.pack("<I", len(d)) + d)


def wav_info(path):
    with open(path, "rb") as f:
        f.read(12); fmt = None
        while True:
            h = f.read(8)
            if len(h) < 8: break
            cid, csz = h[:4], struct.unpack("<I", h[4:])[0]
            if cid == b"fmt ":
                fmt = struct.unpack("<HHIIHH", f.read(16)); f.seek(csz - 16, 1)
            elif cid == b"data": return fmt, f.tell(), csz
            else: f.seek(csz + (csz & 1), 1)
    raise ValueError(path)


def read_wav(path):
    fmt, off, sz = wav_info(path)
    assert fmt[0] == 3 and fmt[5] == 32, fmt
    a = np.memmap(path, dtype="<f4", mode="r", offset=off, shape=(sz // 4,)).reshape(-1, fmt[1])
    return fmt[2], np.array(a[:, 0], dtype=np.float64), np.array(a[:, 1], dtype=np.float64)


# ---------------------------------------------------------------- reaper
def run_reaper_lua(args, done_file, timeout=90):
    if os.path.exists(done_file): os.remove(done_file)
    p = subprocess.Popen([REAPER_BIN, "-newinst", "-nosplash"] + args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    t0 = time.time()
    while not os.path.exists(done_file) and time.time() - t0 < timeout: time.sleep(0.1)
    ok = os.path.exists(done_file)
    time.sleep(0.3)
    p.terminate()
    try: p.wait(timeout=5)
    except subprocess.TimeoutExpired:
        p.kill(); p.wait(timeout=5)
    if not ok: raise RuntimeError("REAPER Lua timed out: " + " ".join(args))
    return open(done_file).read()


def render_rpp(rpp, out, timeout=240, monitor=None):
    if os.path.exists(out): os.remove(out)
    p = subprocess.Popen([REAPER_BIN, "-newinst", "-nosplash", "-renderproject", rpp], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    samples = []; t0 = time.time()
    while p.poll() is None:
        if monitor:
            r = subprocess.run(["ps", "-o", "rss=", "-p", str(p.pid)], capture_output=True, text=True).stdout.strip()
            if r.isdigit(): samples.append((time.time() - t0, int(r) / 1024.0))
            time.sleep(monitor)
        else: time.sleep(0.1)
        if time.time() - t0 > timeout:
            p.kill(); p.wait(); raise RuntimeError(f"render timeout {rpp}")
    if not os.path.exists(out): raise RuntimeError(f"render failed {rpp}: rc={p.returncode}")
    return p.returncode, samples, time.time() - t0


# ---------------------------------------------------------------- parameters
def load_params():
    out = subprocess.run([REF_RENDER, "--print-params"], capture_output=True, text=True, check=True).stdout.splitlines()
    P = {}
    for l in out[1:]:
        c = l.split("\t")
        if len(c) < 9: continue
        P[c[0]] = dict(name=c[1], type=c[2], mn=float(c[3]), mx=float(c[4]), skew=float(c[6]), default=float(c[7]),
                       nch=(len(c[9].split(";")) if len(c) > 9 and c[9] else 0))
    return P


PARAMS = load_params()
BR_OFF = {"stereoIn": 1, "pitchSecOn": 0, "preFxSecOn": 0, "ampSecOn": 0, "eqSecOn": 0, "cabSecOn": 0, "postFxSecOn": 0,
          "wowOn": 0, "octOn": 0, "odOn": 0, "drtOn": 0, "phsrOn": 0, "chrOn": 0, "dlyOn": 0, "revOn": 0, "gateThresh": -96,
          "transpose": 0, "chug": 0, "doublerOn": 0, "tunerMute": 0, "inputGain": 0, "outputGain": 0}
ADV_NAME = {"chug": ("Chug", "last"), "low_cut": ("Low Cut", "first"), "focus_freq": ("Focus Freq", "first"),
            "out_trim": ("Out Trim", "first"), "mode": ("Mode", "first"), "bypass": ("Bypass", "first"),
            "sub_mix": ("Sub Mix", "first"), "engine": ("Chug Engine", "first")}
for _pid in BR_OFF:
    if _pid != "chug":
        assert sum(1 for q in PARAMS.values() if q["name"] == PARAMS[_pid]["name"]) == 1, ("ambiguous name", _pid)


def norm(pid, plain):
    p = PARAMS[pid]
    assert p["skew"] == 1.0, pid
    if p["type"] == "bool": return float(plain)
    if p["type"] == "choice": return plain / (p["nch"] - 1)
    return (plain - p["mn"]) / (p["mx"] - p["mn"])


def cfg_params(kind, adv, extra=None):
    """-> ({(reaper name, rule): normalized}, offline buzzrig_render --set list (always a BuzzRig reference))."""
    base = dict(BR_OFF); base.update(extra or {})
    adv = dict(adv); host = {}; ref = []
    for pid, v in base.items(): ref += ["--set", f"{pid}={v}"]
    if kind == "BR":
        for pid, v in base.items(): host[(PARAMS[pid]["name"], "first")] = norm(pid, v)
        adv.setdefault("engine", 1)
    else:
        adv.pop("engine", None)
    ref += ["--set", f"chugAdv_engine={adv.get('engine', 1)}"]
    for k, v in adv.items():
        name, rule = ADV_NAME[k]
        host[(name, rule if kind == "BR" else "first")] = norm("chugAdv_" + k, v)
        if k != "engine": ref += ["--set", f"chugAdv_{k}={v}"]
    return host, ref


# ---------------------------------------------------------------- Lua
LUA_HEAD = r'''
local log = {}
local function names_of(tr, fx)
  local t = {}
  for i = 0, reaper.TrackFX_GetNumParams(tr, fx) - 1 do
    local _, nm = reaper.TrackFX_GetParamName(tr, fx, i, "")
    t[i] = nm
  end
  return t
end
local function find(names, name, rule)
  local idx = -1
  for i = 0, #names do
    if names[i] == name then
      if rule == "first" then if idx < 0 then idx = i end else idx = i end
    end
  end
  return idx
end
local function setp(tr, fx, names, name, rule, v, tag)
  local i = find(names, name, rule)
  if i < 0 then log[#log+1] = "MISSING_PARAM " .. tag .. " " .. name; return -1 end
  reaper.TrackFX_SetParamNormalized(tr, fx, i, v)
  local got = reaper.TrackFX_GetParamNormalized(tr, fx, i)
  if math.abs(got - v) > 1e-3 then log[#log+1] = string.format("SETMISMATCH %s %s want %.6f got %.6f", tag, name, v, got) end
  return i
end
local function envelope(tr, fx, i, pts, shape)
  local env = reaper.GetFXEnvelope(tr, fx, i, true)
  for _, p in ipairs(pts) do reaper.InsertEnvelopePoint(env, p[1], p[2], shape, 0, false, true) end
  reaper.Envelope_SortPoints(env)
end
local function addtrack(tag, fxname)
  reaper.InsertTrackAtIndex(reaper.CountTracks(0), false)
  local tr = reaper.GetTrack(0, reaper.CountTracks(0) - 1)
  reaper.GetSetMediaTrackInfo_String(tr, "P_NAME", tag, true)
  reaper.SetMediaTrackInfo_Value(tr, "I_NCHAN", 2)
  local fx = reaper.TrackFX_AddByName(tr, fxname, false, -1)
  if fx < 0 then log[#log+1] = "ADD_FAIL " .. tag end
  return tr, fx
end
local function dump(tag, tr, fx, fh)
  local n = reaper.TrackFX_GetNumParams(tr, fx)
  for i = 0, n - 1 do
    local _, nm = reaper.TrackFX_GetParamName(tr, fx, i, "")
    if not nm:find("^MIDI CC") then
      local v = reaper.TrackFX_GetParamNormalized(tr, fx, i)
      local _, f = reaper.TrackFX_GetFormattedParamValue(tr, fx, i, "")
      fh:write(string.format("P|%s|%d|%s|%.9f|%s\n", tag, i, nm, v, f))
    end
  end
  local _, pdc = reaper.TrackFX_GetNamedConfigParm(tr, fx, "pdc")
  fh:write(string.format("PDC|%s|%s\n", tag, tostring(pdc)))
end
'''


def lua_template(tracks, saved, done, dump_path, live_renders):
    L = [LUA_HEAD, f'local dumpfh = io.open("{dump_path}", "w")']
    for t in tracks:
        L += ['do', f'  local tr, fx = addtrack("{t["tag"]}", "{FXNAME[(t["kind"], t["fmt"])]}")',
              '  if fx >= 0 then', '  local names = names_of(tr, fx)']
        for (nm, rule), v in t["host"].items():
            L.append(f'  setp(tr, fx, names, "{nm}", "{rule}", {v!r}, "{t["tag"]}")')
        for nm, rule, pts, shape in t.get("env", []):
            L.append(f'  envelope(tr, fx, find(names, "{nm}", "{rule}"), {{' + ",".join(f"{{{a!r},{b!r}}}" for a, b in pts) + f'}}, {shape})')
        L += [f'  dump("{t["tag"]}", tr, fx, dumpfh)', '  end', 'end']
    L += ['dumpfh:close()']
    for tag, out, wav, dur in live_renders:
        L += ['do', '  for i = 0, reaper.CountTracks(0) - 1 do',
              '    local tr = reaper.GetTrack(0, i); local _, nm = reaper.GetSetMediaTrackInfo_String(tr, "P_NAME", "", false)',
              f'    reaper.SetMediaTrackInfo_Value(tr, "B_MUTE", (nm == "{tag}") and 0 or 1)',
              f'    if nm == "{tag}" then',
              '      local it = reaper.AddMediaItemToTrack(tr); local tk = reaper.AddTakeToMediaItem(it)',
              # API-created items get REAPER's 10 ms auto fades; project() items have none (false R0 != R1, 04-sub-c-satellite-fix)
              '      for _, k in ipairs({"D_FADEINLEN", "D_FADEOUTLEN", "D_FADEINLEN_AUTO", "D_FADEOUTLEN_AUTO"}) do reaper.SetMediaItemInfo_Value(it, k, 0) end',
              f'      reaper.SetMediaItemTake_Source(tk, reaper.PCM_Source_CreateFromFile("{wav}"))',
              f'      reaper.SetMediaItemInfo_Value(it, "D_POSITION", 0); reaper.SetMediaItemInfo_Value(it, "D_LENGTH", {dur})',
              '    end', '  end',
              f'  reaper.GetSetProjectInfo_String(0, "RENDER_FILE", "{os.path.dirname(out)}", true)',
              f'  reaper.GetSetProjectInfo_String(0, "RENDER_PATTERN", "{os.path.basename(out)[:-4]}", true)',
              '  reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT", "ZXZhdyAAAQ==", true)',
              '  reaper.GetSetProjectInfo(0, "RENDER_SETTINGS", 0, true)',
              '  reaper.GetSetProjectInfo(0, "RENDER_CHANNELS", 2, true)', '  reaper.GetSetProjectInfo(0, "RENDER_SRATE", 48000, true)',
              '  reaper.GetSetProjectInfo(0, "RENDER_ADDTOPROJ", 0, true)',
              f'  reaper.GetSet_LoopTimeRange(true, false, 0, {dur}, false)',
              '  reaper.GetSetProjectInfo(0, "RENDER_BOUNDSFLAG", 2, true)',
              '  reaper.Main_OnCommand(42230, 0)',
              f'  log[#log+1] = "LIVE_RENDER_DONE {tag}"',
              '  for i = 0, reaper.CountTracks(0) - 1 do',
              '    local tr = reaper.GetTrack(0, i); reaper.SetMediaTrackInfo_Value(tr, "B_MUTE", 0)',
              '    while reaper.CountTrackMediaItems(tr) > 0 do reaper.DeleteTrackMediaItem(tr, reaper.GetTrackMediaItem(tr, 0)) end',
              '  end', 'end']
    L += [f'reaper.Main_SaveProjectEx(0, "{saved}", 0)', f'local fh = io.open("{done}", "w")',
          'fh:write(table.concat(log, "\\n") .. "\\nOK\\n")', 'fh:close()']
    return "\n".join(L) + "\n"


def lua_dump(done, dump_path, resave=None, wait=0.8):
    s = [LUA_HEAD, 'local t0 = reaper.time_precise()', 'local function step()',
         f'  if reaper.time_precise() - t0 < {wait} then reaper.defer(step); return end',
         f'  local fh = io.open("{dump_path}", "w")',
         '  for i = 0, reaper.CountTracks(0) - 1 do',
         '    local tr = reaper.GetTrack(0, i); local _, nm = reaper.GetSetMediaTrackInfo_String(tr, "P_NAME", "", false)',
         '    if reaper.TrackFX_GetCount(tr) > 0 then dump(nm, tr, 0, fh) end', '  end', '  fh:close()']
    if resave: s.append(f'  reaper.Main_SaveProjectEx(0, "{resave}", 0)')
    s += [f'  local f2 = io.open("{done}", "w"); f2:write("OK\\n"); f2:close()', 'end', 'reaper.defer(step)']
    return "\n".join(s) + "\n"


def parse_dump(path):
    P, PDC = {}, {}
    for l in open(path):
        c = l.rstrip("\n").split("|")
        if c[0] == "P": P.setdefault(c[1], {})[int(c[2])] = (c[3], float(c[4]), c[5])
        elif c[0] == "PDC": PDC[c[1]] = int(c[2]) if c[2].lstrip("-").isdigit() else -1
    return P, PDC


# ---------------------------------------------------------------- rpp
def split_template(path):
    txt = open(path, errors="replace").read().replace("\r\n", "\n"); fx, env = {}, {}
    for part in txt.split("  <TRACK ")[1:]:
        m = re.search(r'^\s*NAME\s+(?:"([^"]+)"|(\S+))', part, re.MULTILINE)
        f = re.search(r'(    <FXCHAIN\b.*?\n    >)', part, re.DOTALL)
        if m and f:
            nm = m.group(1) or m.group(2)
            fx[nm] = f.group(1); env[nm] = ""   # PARMENV blocks live inside the FXCHAIN chunk
    return fx, env


def item(wav, dur, loop=False):
    return f'''    <ITEM
      POSITION 0
      LENGTH {dur:.3f}
      LOOP {1 if loop else 0}
      FADEIN 1 0 0 1 0 0 0
      FADEOUT 1 0 0 1 0 0 0
      VOLPAN 1 0 1 -1
      <SOURCE WAVE
        FILE "{wav}"
      >
    >
'''


def track(n, name, wav, dur, fxc="", envc="", iphase=False, loop=False):
    return f'''  <TRACK {{A1B2C3D4-00{n:02d}-4000-8000-0000000000{n:02d}}}
    NAME "{name}"
    VOLPAN 1 0 -1 -1 1
    NCHAN 2
{"    IPHASE 1" if iphase else ""}
{"    FX 1" if fxc else ""}
    MAINSEND 1 0
{fxc}
{envc}
{item(wav, dur, loop)}  >
'''


def project(out, sr, dur, tracks):
    return f'''<REAPER_PROJECT 0.1 "7.86/macOS-arm64" 1797680000 0
  SAMPLERATE {sr} 1 0
  RENDER_FILE "{out}"
  RENDER_PATTERN ""
  RENDER_FMT 0 2 {sr}
  RENDER_1X 0
  RENDER_RANGE 1 0 {dur:.3f} 18 0
  RENDER_RESAMPLE 3 0 1
  RENDER_ADDTOPROJ 0
  RENDER_STEMS 0
  RENDER_DITHER 0
  <RENDER_CFG
    ZXZhdyAAAQ==
  >
  MASTER_NCH 2 2
  MASTER_VOLUME 1 0 -1 -1 1
{"".join(tracks)}>
'''


# ---------------------------------------------------------------- offline reference
def ref_render(in_wav, out_wav, setargs, extra=()):
    cmd = [REF_RENDER, "--in", in_wav, "--out", out_wav, "--all-off", "--block", "512", "--compensate-latency"] + list(setargs) + list(extra)
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0: raise RuntimeError(r.stderr + r.stdout)
    return read_wav(out_wav)[1]


def lag_scan(M, x, yc, lags=range(-3, 4)):
    n = min(len(M), len(x), len(yc)) - 8; res = {}
    for k in lags:
        a = M[4:n - 4]; b = x[4:n - 4] + yc[4 + k:n - 4 + k]
        res[k] = float(np.max(np.abs(a - b)))
    return min(res, key=res.get), res


def lag_scan2(a, b, lags):
    """best lag k minimizing max|a[n+k]-b[n]|"""
    n = min(len(a), len(b)) - 300; res = {k: float(np.max(np.abs(a[300 + k:n + k] - b[300:n]))) for k in lags}
    return min(res, key=res.get), res


def info(msg): print("INFO  " + msg, flush=True)


def D(x): return float(np.max(np.abs(np.diff(x))))
def finite(x): return bool(np.all(np.isfinite(x)))
def mx(x): return float(np.max(np.abs(x)))


# ---------------------------------------------------------------- main
def main():
    work = os.path.abspath(sys.argv[1]); os.makedirs(work, exist_ok=True)
    only = set(a.upper() for a in sys.argv[2:]) or {"H1", "H2", "H3", "H4", "H5", "H6"}
    t_start = time.time()
    _, dL, dR = read_wav(DI_WAV)
    a = int(CLIP_START * 48000); b = a + int(CLIP_SEC * 48000)
    clip = os.path.join(work, "di_clip.wav"); write_wav(clip, dL[a:b], dR[a:b], 48000)
    di = dL[a:b].astype(np.float32).astype(np.float64)
    print(f"DI clip {CLIP_START}..{CLIP_START + CLIP_SEC} s of DI_A01, peak {mx(di):.3f}")
    probes = {}
    for sr in (48000, 96000):
        n = int(4 * sr); L = np.zeros(n, np.float32)
        for t in (0.3, 1.0, 2.0, 3.0): L[int(round(t * sr))] = 0.5
        p = os.path.join(work, f"probe_{sr}.wav"); write_wav(p, L, L, sr); probes[sr] = (p, L.astype(np.float64))
    di4 = os.path.join(work, "di_clip4.wav"); write_wav(di4, dL[a:a + 4 * 48000], dR[a:a + 4 * 48000], 48000)
    t96 = np.arange(4 * 96000) / 96000.0; ph = t96 % 1.0
    syn96 = (0.25 * np.exp(-ph * 6.0) * (ph < 0.9) * (np.sin(2 * np.pi * 82.4 * t96) + 0.5 * np.sin(2 * np.pi * 164.8 * t96 + 0.3)
                                                    + 0.3 * np.sin(2 * np.pi * 247.2 * t96))).astype(np.float32)
    syn96_wav = os.path.join(work, "syn96.wav"); write_wav(syn96_wav, syn96, syn96, 96000)

    cfgs = {  # suffix -> (kind, chugAdv values, extra BuzzRig values)
        "h1": ("BR", {"engine": 1, "chug": 63, "low_cut": 120, "focus_freq": 200, "out_trim": -3.5, "mode": 1, "sub_mix": 70}, {"inputGain": 6}),
        "sh1": ("SAT", {"chug": 63, "low_cut": 120, "focus_freq": 200, "out_trim": -3.5, "mode": 1, "sub_mix": 70}, None),
        "leg": ("BR", {"engine": 0}, None),
        "byp": ("BR", {"engine": 1, "chug": 50, "bypass": 1}, None),
        "adv": ("BR", {"engine": 1, "chug": 50}, None),
        "adv50": ("BR", {"engine": 1, "chug": 50, "sub_mix": 50}, None),
        "adv100": ("BR", {"engine": 1, "chug": 50, "sub_mix": 100}, None),
        "sbyp": ("SAT", {"chug": 50, "bypass": 1}, None),
        "sat": ("SAT", {"chug": 50}, None),
        "sat50": ("SAT", {"chug": 50, "sub_mix": 50}, None),
        "sat100": ("SAT", {"chug": 50, "sub_mix": 100}, None),
    }
    SUBENV = (*ADV_NAME["sub_mix"], [(0.0, 0.0), (4.0, 1.0), (8.0, 0.0)], 0)
    BYPENV = (*ADV_NAME["bypass"], [(0.0, 0.0), (4.0, 1.0)], 1)
    ENVS = {"adva": ("adv", SUBENV), "sata": ("sat", SUBENV), "advb": ("adv", BYPENV), "satb": ("sat", BYPENV)}
    tracks = []; refargs = {}
    for fmt in FORMATS:
        for suf, (kind, adv, extra) in cfgs.items():
            h, r = cfg_params(kind, adv, extra); refargs[suf] = r
            tracks.append(dict(tag=f"{fmt}_{suf}", kind=kind, fmt=fmt, host=h))
        for suf, (base, env) in ENVS.items():
            kind, adv, extra = cfgs[base]; h, r = cfg_params(kind, adv, extra)
            tracks.append(dict(tag=f"{fmt}_{suf}", kind=kind, fmt=fmt, host=h, env=[env]))
    live = [(f"{fmt}_{s}", os.path.join(work, f"live_{fmt}_{s}.wav"), clip, CLIP_SEC) for fmt in FORMATS for s in ("h1", "sh1")]
    live += [(f"{fmt}_{s}", os.path.join(work, f"live2_{fmt}_{s}.wav"), clip, CLIP_SEC) for fmt in FORMATS for s in ("h1", "sh1")]  # second pass (info)
    for _, o, _, _ in live:
        if os.path.exists(o): os.remove(o)
    tmpl = os.path.join(work, "template.rpp"); done = os.path.join(work, "template_done.txt"); dumpA = os.path.join(work, "dump_A.txt")
    lua = os.path.join(work, "template.lua")
    open(lua, "w").write(lua_template(tracks, tmpl, done, dumpA, live))
    out = run_reaper_lua(["-new", lua], done, timeout=300)
    print("template log:", [l for l in out.splitlines() if l and l != "OK"])
    if "MISSING_PARAM" in out or "ADD_FAIL" in out or "SETMISMATCH" in out: raise RuntimeError("template: " + out)
    FX, ENV = split_template(tmpl)
    dumpA_P, _ = parse_dump(dumpA)
    for tr in tracks: assert tr["tag"] in FX, tr["tag"]

    def rp(name, out, sr, dur, trs):
        p = os.path.join(work, name + ".rpp"); open(p, "w").write(project(out, sr, dur, trs)); return p

    def single(tag, wav, name, sr=48000, dur=CLIP_SEC):
        out = os.path.join(work, name + ".wav")
        render_rpp(rp(name, out, sr, dur, [track(1, "DUT", wav, dur, FX[tag], ENV[tag])]), out)
        return read_wav(out)[1]

    d58 = os.path.join(work, "di_clip_delayed58.wav")
    write_wav(d58, np.concatenate([np.zeros(58), dL[a:b - 58]]), np.concatenate([np.zeros(58), dR[a:b - 58]]), 48000)

    # ================= H1
    if "H1" in only:
        print("\n== H1 save / restore ==")
        for fmt in FORMATS:
            for kind, suf in (("BR", "h1"), ("SAT", "sh1")):
                tag = f"{fmt}_{suf}"; nm = f"{fmt} {'BuzzRig' if kind == 'BR' else 'satellite'}"
                p1 = os.path.join(work, f"h1_{tag}_P1.rpp"); o1 = os.path.join(work, f"h1_{tag}_R1.wav")
                open(p1, "w").write(project(o1, 48000, CLIP_SEC, [track(1, tag, clip, CLIP_SEC, FX[tag], ENV[tag])]))
                render_rpp(p1, o1); R1 = read_wav(o1)[1]
                dumpB = os.path.join(work, f"dump_B_{tag}.txt"); doneB = os.path.join(work, f"doneB_{tag}.txt"); P2 = os.path.join(work, f"h1_{tag}_P2.rpp")
                lb = os.path.join(work, f"dump_B_{tag}.lua"); open(lb, "w").write(lua_dump(doneB, dumpB, resave=P2))
                run_reaper_lua([p1, lb], doneB, timeout=90)
                o2 = os.path.join(work, f"h1_{tag}_R2.wav")
                txt = open(P2).read()
                print("  re-saved project render settings:", re.findall(r'^\s*(RENDER_FILE .*|RENDER_PATTERN .*|RENDER_RANGE .*)$', txt, re.M))
                txt = re.sub(r'RENDER_FILE "[^"]*"', f'RENDER_FILE "{o2}"', txt)
                txt = re.sub(r'RENDER_PATTERN "[^"]*"', 'RENDER_PATTERN ""', txt)
                P2r = os.path.join(work, f"h1_{tag}_P2r.rpp"); open(P2r, "w").write(txt)
                render_rpp(P2r, o2); R2 = read_wav(o2)[1]
                pa = dumpA_P[tag]; pbA, pdcb = parse_dump(dumpB); pb = pbA[tag]
                bad = [(i, pa[i][0], pa[i][1], pb.get(i, (None, None))[1]) for i in pa if i not in pb or abs(pa[i][1] - pb[i][1]) > 1e-6]
                verdict(f"{nm} H1a values restored ({len(pa)} params compared)", len(bad) == 0 and len(pa) > 5, f"mismatches {bad[:4]}")
                liv = os.path.join(work, f"live_{tag}.wav")
                n = min(len(R1), len(R2)); d12 = mx(R1[:n] - R2[:n]); pk = mx(R1)
                verdict(f"{nm} H1b audio R1 (saved project) == R2 (reopened and re-saved)", d12 <= 1e-6 and abs(len(R1) - len(R2)) <= 2 and pk > 0.05 and finite(R2),
                        f"max|R1-R2| {d12:.2e}, peak {pk:.3f}, len {len(R1)}/{len(R2)}")
                if os.path.exists(liv):
                    R0 = read_wav(liv)[1]; n = min(len(R0), len(R1)); d01 = mx(R0[:n] - R1[:n])
                    verdict(f"{nm} H1b audio R0 (live instance before save) == R1", d01 <= 1e-6 and abs(len(R0) - len(R1)) <= 2,
                            f"max|R0-R1| {d01:.2e}, len {len(R0)}/{len(R1)}")
                else: verdict(f"{nm} H1b audio R0 (live instance before save) == R1", None, "in-instance render (action 42230) produced no file")
                l2 = os.path.join(work, f"live2_{tag}.wav")
                if os.path.exists(l2) and os.path.exists(liv):
                    R0b = read_wav(l2)[1]; n = min(len(R0b), len(R1)); dd = np.abs(R0[:n] - R1[:n]); tt = np.nonzero(dd > 1e-6)[0]
                    print(f"  info {nm}: R0 deviates from R1 in {len(tt)} samples, last at {tt[-1] / 48000.0 if len(tt) else 0:.3f} s; "
                          f"second in-instance render of the same track vs R1: max {mx(R0b[:n] - R1[:n]):.2e}")
                if kind == "BR":
                    y = ref_render(clip, os.path.join(work, "h1_ref.wav"), refargs[suf]); n = min(len(y), len(R1))
                    print(f"  info {nm}: max|R1 - offline buzzrig_render| {mx(R1[:n] - y[:n]):.2e}")
                exp = 116 if kind == "BR" else 58
                verdict(f"{nm} H1c scan + reported PDC after reopen (expected {exp})", pdcb.get(tag) == exp, f"PDC {pdcb.get(tag)}")
                print("  values after reopen:", {f"{pb[i][0]}#{i}": pb[i][2] for i in pb if pb[i][0] in ("Chug", "Low Cut", "Focus Freq", "Out Trim", "Mode", "Sub Mix", "Chug Engine", "Input Gain")})

    # ================= H2
    if "H2" in only:
        print("\n== H2 PDC in the host graph ==")
        for sr in (48000, 96000):
            probe, imp = probes[sr]; dur = 4.0
            expPDC = {"leg": 58, "byp": 116, "adv": 116, "sbyp": 58, "sat": 58} if sr == 48000 else {"leg": 115, "byp": 230, "adv": 230, "sbyp": 115, "sat": 115}
            for fmt in FORMATS:
                tg = {s: f"{fmt}_{s}" for s in ("leg", "byp", "adv", "sbyp", "sat")}
                qp = os.path.join(work, f"h2q_{fmt}_{sr}.rpp")
                open(qp, "w").write(project(os.path.join(work, "q.wav"), sr, 1.0, [track(i + 1, t, probe, 1.0, FX[t], ENV[t]) for i, t in enumerate(tg.values())]))
                dq = os.path.join(work, f"h2q_{fmt}_{sr}.txt"); dn = os.path.join(work, f"h2q_{fmt}_{sr}.done"); lq = os.path.join(work, f"h2q_{fmt}_{sr}.lua")
                open(lq, "w").write(lua_dump(dn, dq)); run_reaper_lua([qp, lq], dn, timeout=90)
                _, pdcq = parse_dump(dq)
                for s, t in tg.items():
                    nm = f"{fmt} {'satellite' if s.startswith('s') else 'BuzzRig'} {s} @{sr // 1000}k"
                    verdict(f"{nm} H2 reported PDC == {expPDC[s]}", pdcq.get(t) == expPDC[s], f"PDC {pdcq.get(t)}")
                for s in ("byp", "sbyp", "leg"):
                    t = f"{fmt}_{s}"; out = os.path.join(work, f"h2_{t}_{sr}.wav")
                    render_rpp(rp(f"h2_{t}_{sr}", out, sr, dur, [track(1, "DUT", probe, dur, FX[t], ENV[t]), track(2, "DRY", probe, dur)]), out)
                    M = read_wav(out)[1]; nm = f"{fmt} {'satellite' if s.startswith('s') else 'BuzzRig'} {s} @{sr // 1000}k"
                    if s == "leg":
                        ok = True; det = []
                        for ti in (0.3, 1.0, 2.0, 3.0):
                            c = int(round(ti * sr)); seg = M[c - 400:c + 400]; k = int(np.argmax(np.abs(seg))) - 400
                            ok = bool(ok and abs(k) <= 1 and abs(seg[k + 400]) >= 0.9); det.append((k, round(float(seg[k + 400]), 3)))
                        verdict(f"{nm} H2b impulse peaks (offset, value) within +-1 sample, >= 0.9", ok, str(det))
                    else:
                        d = mx(M[:len(imp)] - 2 * imp)
                        verdict(f"{nm} H2a bypass: master == 2*input", d <= 1e-6, f"max|diff| {d:.2e}")
                src = di4 if sr == 48000 else syn96_wav
                xin = (dL[a:a + 4 * 48000] if sr == 48000 else syn96.astype(np.float64)).astype(np.float32).astype(np.float64)
                yref = ref_render(src, os.path.join(work, f"h2_ref_{sr}.wav"), refargs["adv"])
                for s in ("adv", "sat"):
                    t = f"{fmt}_{s}"; out = os.path.join(work, f"h2c_{t}_{sr}.wav")
                    render_rpp(rp(f"h2c_{t}_{sr}", out, sr, dur, [track(1, "DUT", src, dur, FX[t], ENV[t]), track(2, "DRY", src, dur)]), out)
                    M = read_wav(out)[1]; kb, res = lag_scan(M, xin, yref)
                    nm = f"{fmt} {'BuzzRig Advanced' if s == 'adv' else 'satellite'} Chug 50% @{sr // 1000}k"
                    verdict(f"{nm} H2c master == dry + offline ref", abs(kb) <= 1 and res[0] <= 1e-4 and mx(M) > 0.05,
                            f"best lag {kb:+d}, residual by lag { {k: float('%.1e' % v) for k, v in res.items()} }")

    # ================= H3
    if "H3" in only:
        print("\n== H3 automation of Sub Mix ==")
        r0 = ref_render(clip, os.path.join(work, "h3_ref0.wav"), refargs["adv"])
        rA = ref_render(clip, os.path.join(work, "h3_refA.wav"), refargs["adv"], ["--automate-env", "chugAdv_sub_mix=0:0,4:100,8:0"])
        r100 = ref_render(clip, os.path.join(work, "h3_ref100.wav"), refargs["adv100"])
        print(f"  offline ref: D(sub0) {D(r0):.5f}  D(auto) {D(rA):.5f}  D(sub100) {D(r100):.5f}  peak(auto) {mx(rA):.3f}")
        for fmt in FORMATS:
            for auto, st0, st100, nm in (("adva", "adv", "adv100", "BuzzRig"), ("sata", "sat", "sat100", "satellite")):
                yA = single(f"{fmt}_{auto}", clip, f"h3_{fmt}_{auto}"); y0 = single(f"{fmt}_{st0}", clip, f"h3_{fmt}_{st0}"); y100 = single(f"{fmt}_{st100}", clip, f"h3_{fmt}_{st100}")
                n = min(len(yA), len(rA), len(y0), len(y100))
                Dh, Dr = D(yA[:n]), D(rA[:n]); Ds = max(D(y0[:n]), D(y100[:n]))
                verdict(f"{fmt} {nm} H3a automation without steps/clicks", Dh <= 1.25 * max(Dr, Ds) and finite(yA),
                        f"D_host_auto {Dh:.5f}, D_ref_auto {Dr:.5f}, D_host_static0 {D(y0[:n]):.5f}, D_host_static100 {D(y100[:n]):.5f}")
                if kind_sat := (nm == "satellite"):
                    yd = single(f"{fmt}_{auto}", d58, f"h3d_{fmt}_{auto}"); yb_a = single(f"{fmt}_adva", clip, f"h3b_{fmt}_adva")
                    kb, res = lag_scan2(yd, yb_a, range(-130, 131))
                    info(f"{fmt} H3 satellite automation fed with input delayed by 58 samples vs BuzzRig automation: best lag {kb:+d}, max|diff| {res[kb]:.2e}")
                E = mx(yA[:n] - rA[:n]); act = mx(yA[:n] - y0[:n]); pk = mx(rA[:n])
                verdict(f"{fmt} {nm} H3b envelope acts and matches offline automation", (E <= 0.02 * pk) if act > 1e-3 else None,
                        f"max|host-ref| {E:.2e} (limit {0.02 * pk:.2e}), max|auto-static0| {act:.2e}")

    # ================= H4
    if "H4" in only:
        print("\n== H4 BuzzRig and satellite, two live instances ==")
        for fmt in FORMATS:
            for sub, (tb, ts) in (("0", ("adv", "sat")), ("50", ("adv50", "sat50")), ("100", ("adv100", "sat100"))):
                out = os.path.join(work, f"h4_{fmt}_{sub}.wav")
                render_rpp(rp(f"h4_{fmt}_{sub}", out, 48000, CLIP_SEC, [track(1, "BR", clip, CLIP_SEC, FX[f"{fmt}_{tb}"], ENV[f"{fmt}_{tb}"]),
                                                                      track(2, "SAT", clip, CLIP_SEC, FX[f"{fmt}_{ts}"], ENV[f"{fmt}_{ts}"], iphase=True)]), out)
                M = read_wav(out)[1]
                yb = single(f"{fmt}_{tb}", clip, f"h4s_{fmt}_{tb}"); ys = single(f"{fmt}_{ts}", clip, f"h4s_{fmt}_{ts}")
                n = min(len(yb), len(ys))
                verdict(f"{fmt} H4 BuzzRig Advanced == satellite, Sub {sub} %", mx(M) <= 1e-6 and mx(yb) > 0.05,
                        f"max|master (BR - SAT)| {mx(M):.2e}; single-track renders max|BR-SAT| {mx(yb[:n] - ys[:n]):.2e}; BuzzRig peak {mx(yb):.3f}")
                if sub != "0":
                    y58 = single(f"{fmt}_{ts}", d58, f"h4d_{fmt}_{ts}"); kb, res = lag_scan2(y58, yb, range(-130, 131))
                    info(f"{fmt} H4 Sub {sub} %: satellite fed with input delayed by 58 samples vs BuzzRig: best lag {kb:+d}, max|diff| {res[kb]:.2e} "
                         f"(undelayed satellite vs BuzzRig: {mx(yb[:n] - ys[:n]):.2e})")

    # ================= H6
    if "H6" in only:
        print("\n== H6 bypass ==")
        for fmt in FORMATS:
            for nm, auto, st in (("BuzzRig", "advb", "adv"), ("satellite", "satb", "sat")):
                ya = single(f"{fmt}_{auto}", clip, f"h6_{fmt}_{auto}"); ys = single(f"{fmt}_{st}", clip, f"h6_{fmt}_{st}")
                n = min(len(ya), len(ys), len(di)); sr = 48000
                e1 = mx(ya[:int(3.9 * sr)] - ys[:int(3.9 * sr)]); e2 = mx(ya[int(4.5 * sr):n] - di[int(4.5 * sr):n])
                verdict(f"{fmt} {nm} H6 bypass 0->1 at 4 s via envelope", e1 <= 1e-6 and e2 <= 1e-6 and finite(ya),
                        f"t<3.9 s vs static Advanced {e1:.2e}, t>4.5 s vs input {e2:.2e}")

    # ================= H5
    if "H5" in only:
        print("\n== H5 10-minute offline render, Advanced Sub 100 %, 48 kHz ==")
        dur = 600.0
        for fmt in FORMATS:
            for nm, suf in (("BuzzRig", "adv100"), ("satellite", "sat100")):
                t = f"{fmt}_{suf}"; out = os.path.join(work, f"h5_{t}.wav")
                p = rp(f"h5_{t}", out, 48000, dur, [track(1, "DUT", DI_WAV, dur, FX[t], ENV[t], loop=True)])
                rc, samples, wall = render_rpp(p, out, timeout=3600, monitor=2.0)
                fmtinfo, off, sz = wav_info(out); frames = sz // (4 * fmtinfo[1])
                mm = np.memmap(out, dtype="<f4", mode="r", offset=off, shape=(sz // 4,))
                nan = 0; peak = 0.0
                for i in range(0, len(mm), 1 << 24):
                    c = np.asarray(mm[i:i + (1 << 24)]); nan += int(np.count_nonzero(~np.isfinite(c))); peak = max(peak, float(np.nanmax(np.abs(c))))
                del mm
                r = np.array([s[1] for s in samples]); k = len(r)
                base = float(np.median(r[int(0.2 * k):max(int(0.3 * k), int(0.2 * k) + 1)])) if k >= 10 else float("nan")
                end = float(np.median(r[int(0.9 * k):])) if k >= 10 else float("nan")
                growth = end - base
                ok = rc == 0 and abs(frames - int(dur * 48000)) <= 1 and nan == 0 and peak < 8 and growth <= 40.0
                verdict(f"{fmt} {nm} H5 10 min render", ok,
                        f"rc {rc}, frames {frames} (want {int(dur * 48000)}), NaN/Inf {nan}, peak {peak:.3f}, wall {wall:.0f} s ({dur / wall:.1f}x realtime), "
                        f"RSS samples {k}: first {r[0]:.0f} MB, base(20-30%) {base:.0f}, end(last 10%) {end:.0f}, max {r.max():.0f}, growth {growth:+.1f} MB")
                np.savetxt(os.path.join(work, f"h5_rss_{t}.csv"), np.array(samples), fmt="%.1f", delimiter=",", header="t_s,rss_MB")
                os.remove(out)

    fails = [n for n, ok in RESULTS if ok is False]; inc = sum(o is None for _, o in RESULTS)
    print(f"\n{'ALL PASS' if not fails and not inc else str(len(fails)) + ' FAIL / ' + str(inc) + ' INCONCLUSIVE'}  ({len(RESULTS)} checks, {time.time() - t_start:.0f} s)")
    sys.exit(1 if fails else 0)


main()
