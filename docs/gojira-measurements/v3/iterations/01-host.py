#!/usr/bin/env python3
"""01-host · REAPER host PDC, pan & parallel dry null verification for BuzzRig AU and VST3.

Tests saved AU and VST3 states reopened WITHOUT UI in fresh REAPER instances:
- Primary 48 kHz (16 cases): AU & VST3 x 8 M0 combinations (Live/HQ x WOW off/on x OCT off/on),
  all other sections OFF, 0 st, WOW Mix 0%, OCT Dry 100%, Stereo In ON.
- Extra sample rates (8 cases): 44.1 kHz and 96 kHz for AU & VST3 (live_dry & hq_wow_oct).
- Extra 1x offline check (4 cases): RENDER_1X=2 at 48 kHz for AU & VST3 (live_dry & hq_dry).
- Impulses from immediately after start (25 ms = 1200 smp @ 48k, 50 ms) through stabilized (3.00 s),
  plus L-only (0.15 s) and R-only (0.25 s) stereo pan/separation checks.

Usage:
  uv run --with numpy python3 docs/gojira-measurements/v3/iterations/01-host.py <work_dir>
"""
import hashlib
import math
import os
import re
import struct
import subprocess
import sys
import time
import numpy as np

REAPER_BIN = "/Applications/REAPER.app/Contents/MacOS/REAPER"
DUR_SEC = 3.5

# Impulse schedule: (name, time_sec, amp_L, amp_R)
IMPULSES = [
    ("imp0_25ms",   0.025, 0.5, 0.5),
    ("imp1_50ms",   0.050, 0.5, 0.5),
    ("imp2_Lonly",  0.150, 0.5, 0.0),
    ("imp3_Ronly",  0.250, 0.0, 0.5),
    ("imp4_1500ms", 1.500, 0.5, 0.5),
    ("imp5_3000ms", 3.000, 0.5, 0.5),
]

# 8 M0 combinations: (case_id, pitchHq, wowOn, octOn, exp_48k, exp_44k, exp_96k)
MODES = [
    ("live_dry",     0, 0, 0,   58,   53,  115),
    ("live_wow",     0, 1, 0,  116,  106,  230),
    ("live_oct",     0, 0, 1,  116,  106,  230),
    ("live_wow_oct", 0, 1, 1,  174,  159,  345),
    ("hq_dry",       1, 0, 0, 1023, 1023, 2047),
    ("hq_wow",       1, 1, 0, 1081, 1076, 2162),
    ("hq_oct",       1, 0, 1, 1081, 1076, 2162),
    ("hq_wow_oct",   1, 1, 1, 1139, 1129, 2277),
]

FORMATS = [
    ("AU",   "AU: BuzzRig (BuzzOuter)"),
    ("VST3", "VST3: BuzzRig (BuzzOuter)"),
]


def write_wav_f32(path, L, R, sr):
    inter = np.empty(len(L) * 2, dtype="<f4")
    inter[0::2] = L
    inter[1::2] = R
    data = inter.tobytes()
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVE")
        f.write(b"fmt " + struct.pack("<IHHIIHH", 16, 3, 2, sr, sr * 8, 8, 32))
        f.write(b"data" + struct.pack("<I", len(data)) + data)


def read_wav(path):
    with open(path, "rb") as f:
        raw = f.read()
    pos = 12
    fmt = None
    data = None
    while pos < len(raw):
        cid = raw[pos:pos + 4]
        csz = struct.unpack("<I", raw[pos + 4:pos + 8])[0]
        if cid == b"fmt ":
            fmt = struct.unpack("<HHIIHH", raw[pos + 8:pos + 24])
        elif cid == b"data":
            data = raw[pos + 8:pos + 8 + csz]
        pos += 8 + csz + (csz & 1)
    tag, ch, sr, _, _, bits = fmt
    if tag == 3 and bits == 32:
        arr = np.frombuffer(data, dtype="<f4").reshape(-1, ch)
        return sr, arr[:, 0].astype(np.float64), arr[:, 1].astype(np.float64)
    raise ValueError(f"Unsupported WAV format: {fmt}")


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def db(x):
    return 20.0 * math.log10(max(abs(x), 1e-12))


def make_probe_wav(path, sr):
    n = int(round(sr * DUR_SEC))
    L = np.zeros(n, dtype=np.float32)
    R = np.zeros(n, dtype=np.float32)
    for _, t, aL, aR in IMPULSES:
        idx = int(round(t * sr))
        L[idx] = aL
        R[idx] = aR
    write_wav_f32(path, L, R, sr)
    return L.astype(np.float64), R.astype(np.float64)


def run_reaper_lua(args, done_file, timeout=30):
    if os.path.exists(done_file):
        os.remove(done_file)
    p = subprocess.Popen(
        [REAPER_BIN, "-newinst", "-nosplash"] + args,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    t0 = time.time()
    while not os.path.exists(done_file) and (time.time() - t0) < timeout:
        time.sleep(0.1)
    p.terminate()
    try:
        p.wait(timeout=3)
    except subprocess.TimeoutExpired:
        p.kill()
        p.wait(timeout=3)
    if not os.path.exists(done_file):
        raise RuntimeError(f"REAPER Lua script timed out waiting for {done_file}")
    return open(done_file).read()


def generate_saved_chunks(work_dir):
    saved_rpp = os.path.join(work_dir, "all_states_saved.rpp")
    done_file = os.path.join(work_dir, "save_done.txt")
    lua_path = os.path.join(work_dir, "save_states.lua")

    lua_lines = [
        'local log = {}',
        'local function set_by_name(tr, fx, target_name, norm_val)',
        '  local n = reaper.TrackFX_GetNumParams(tr, fx)',
        '  for i = 0, n - 1 do',
        '    local _, nm = reaper.TrackFX_GetParamName(tr, fx, i, "")',
        '    if nm == target_name then',
        '      reaper.TrackFX_SetParamNormalized(tr, fx, i, norm_val)',
        '      return i',
        '    end',
        '  end',
        '  log[#log+1] = "MISSING_PARAM " .. target_name',
        '  return -1',
        'end',
    ]

    track_specs = []
    for fmt_id, fx_name in FORMATS:
        for mode_id, hq, wow, oct_, e48, e44, e96 in MODES:
            tr_name = f"{fmt_id}_{mode_id}"
            track_specs.append((tr_name, fmt_id, fx_name, mode_id, hq, wow, oct_, e48, e44, e96))
            lua_lines += [
                'do',
                '  reaper.InsertTrackAtIndex(reaper.CountTracks(0), false)',
                '  local tr = reaper.GetTrack(0, reaper.CountTracks(0) - 1)',
                f'  reaper.GetSetMediaTrackInfo_String(tr, "P_NAME", "{tr_name}", true)',
                f'  local fx = reaper.TrackFX_AddByName(tr, "{fx_name}", false, -1)',
                '  if fx < 0 then log[#log+1] = "ADD_FAIL ' + tr_name + '" end',
                '  set_by_name(tr, fx, "Input Gain", 0.5)',
                '  set_by_name(tr, fx, "Output Gain", 0.5)',
                '  set_by_name(tr, fx, "Stereo Input", 1.0)',
                '  set_by_name(tr, fx, "Noise Gate", 0.0)',
                '  set_by_name(tr, fx, "Transpose", 0.5)',
                f'  set_by_name(tr, fx, "Pitch HQ (Ultra)", {hq}.0)',
                '  set_by_name(tr, fx, "Pitch Section", 1.0)',
                '  set_by_name(tr, fx, "Pre-FX Section", 0.0)',
                '  set_by_name(tr, fx, "Amp Section", 0.0)',
                '  set_by_name(tr, fx, "EQ Section", 0.0)',
                '  set_by_name(tr, fx, "Cab Section", 0.0)',
                '  set_by_name(tr, fx, "Post-FX Section", 0.0)',
                f'  set_by_name(tr, fx, "WOW On", {wow}.0)',
                '  set_by_name(tr, fx, "WOW Mix", 0.0)',
                f'  set_by_name(tr, fx, "OCT On", {oct_}.0)',
                '  set_by_name(tr, fx, "OCT Dry", 1.0)',
                '  set_by_name(tr, fx, "OCT -1", 0.0)',
                '  set_by_name(tr, fx, "OCT -2", 0.0)',
                '  set_by_name(tr, fx, "Chug", 0.0)',
                '  set_by_name(tr, fx, "Doubler", 0.0)',
                'end',
            ]

    lua_lines += [
        f'reaper.Main_SaveProjectEx(0, "{saved_rpp}", 0)',
        f'local fh = io.open("{done_file}", "w")',
        'fh:write(table.concat(log, "\\n") .. "\\nOK\\n")',
        'fh:close()',
    ]
    with open(lua_path, "w") as f:
        f.write("\n".join(lua_lines) + "\n")

    out = run_reaper_lua(["-new", lua_path], done_file, timeout=30)
    if "MISSING_PARAM" in out or "ADD_FAIL" in out:
        raise RuntimeError(f"Errors saving states:\n{out}")

    rpp_text = open(saved_rpp, "r", errors="replace").read().replace("\r\n", "\n")
    chunks = {}
    parts = rpp_text.split("  <TRACK ")
    for part in parts[1:]:
        m_name = re.search(r'^\s*NAME\s+(?:"([^"]+)"|(\S+))', part, re.MULTILINE)
        if not m_name:
            continue
        tr_name = m_name.group(1) or m_name.group(2)
        m_fx = re.search(r'(    <FXCHAIN\b.*?\n    >)', part, re.DOTALL)
        if m_fx:
            chunks[tr_name] = m_fx.group(1)
    missing = [s[0] for s in track_specs if s[0] not in chunks]
    if missing:
        raise RuntimeError(f"Failed to extract FXCHAIN chunks for: {missing}")
    return chunks, track_specs


def query_reopened_pdc(work_dir, saved_rpp_path):
    done_file = os.path.join(work_dir, "pdc_query.txt")
    lua_path = os.path.join(work_dir, "pdc_query.lua")
    with open(lua_path, "w") as f:
        f.write(f"""
local t0 = reaper.time_precise()
local out = {{}}
local function snap(tag)
  for i = 0, reaper.CountTracks(0) - 1 do
    local tr = reaper.GetTrack(0, i)
    local _, tname = reaper.GetSetMediaTrackInfo_String(tr, "P_NAME", "", false)
    local ok, pdc = reaper.TrackFX_GetNamedConfigParm(tr, 0, "pdc")
    out[#out+1] = string.format("%s|%s|%s", tag, tname, tostring(pdc))
  end
end
snap("t0")
local function step()
  if reaper.time_precise() - t0 < 0.5 then
    reaper.defer(step)
  else
    snap("t05")
    local fh = io.open("{done_file}", "w")
    fh:write(table.concat(out, "\\n") .. "\\n")
    fh:close()
  end
end
reaper.defer(step)
""")
    txt = run_reaper_lua([saved_rpp_path, lua_path], done_file, timeout=30)
    res = {}
    for line in txt.strip().splitlines():
        tag, tname, pdc = line.split("|")
        res.setdefault(tname, {})[tag] = int(pdc) if pdc.lstrip("-").isdigit() else -1
    return res


def make_render_rpp(in_wav, out_wav, fxchain_chunk, sr, parallel_dry_invert=False, render_1x=0):
    dry_track = ""
    if parallel_dry_invert:
        dry_track = f'''  <TRACK {{A1B2C3D4-0002-4000-8000-000000000002}}
    NAME "DryInv"
    VOLPAN 1 0 -1 -1 1
    IPHASE 1
    NCHAN 2
    FX 0
    MAINSEND 1 0
    <ITEM
      POSITION 0
      LENGTH {DUR_SEC:.3f}
      FADEIN 1 0 0 1 0 0 0
      FADEOUT 1 0 0 1 0 0 0
      VOLPAN 1 0 1 -1
      <SOURCE WAVE
        FILE "{in_wav}"
      >
    >
  >
'''
    return f'''<REAPER_PROJECT 0.1 "7.86/macOS-arm64" 1797680000 0
  SAMPLERATE {sr} 1 0
  RENDER_FILE "{out_wav}"
  RENDER_PATTERN ""
  RENDER_FMT 0 2 {sr}
  RENDER_1X {render_1x}
  RENDER_RANGE 1 0 {DUR_SEC:.3f} 18 0
  RENDER_RESAMPLE 3 0 1
  RENDER_ADDTOPROJ 0
  RENDER_STEMS 0
  RENDER_DITHER 0
  <RENDER_CFG
    ZXZhdyAAAQ==
  >
  MASTER_NCH 2 2
  MASTER_VOLUME 1 0 -1 -1 1
  <TRACK {{A1B2C3D4-0001-4000-8000-000000000001}}
    NAME "DUT"
    VOLPAN 1 0 -1 -1 1
    NCHAN 2
    FX 1
    MAINSEND 1 0
{fxchain_chunk}
    <ITEM
      POSITION 0
      LENGTH {DUR_SEC:.3f}
      FADEIN 1 0 0 1 0 0 0
      FADEOUT 1 0 0 1 0 0 0
      VOLPAN 1 0 1 -1
      <SOURCE WAVE
        FILE "{in_wav}"
      >
    >
  >
{dry_track}>
'''


def render_rpp(rpp_path, out_wav):
    if os.path.exists(out_wav):
        os.remove(out_wav)
    cmd = [REAPER_BIN, "-newinst", "-nosplash", "-renderproject", rpp_path]
    res = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
    if res.returncode != 0 or not os.path.exists(out_wav):
        raise RuntimeError(f"Render failed for {rpp_path}: rc={res.returncode}\n{res.stderr}")
    return read_wav(out_wav)


def measure_impulse_offset(sig, center_idx, half_win):
    i0 = max(0, center_idx - half_win)
    i1 = min(len(sig), center_idx + half_win)
    seg = sig[i0:i1]
    pk_rel = int(np.argmax(np.abs(seg)))
    pk_val = float(seg[pk_rel])
    offset = (i0 + pk_rel) - center_idx
    return offset, pk_val


def run_case(work_dir, tag, fx_chunk, probe_wav, sr, exp_pdc, pdc0, pdc05, render_1x=0):
    wet_rpp = os.path.join(work_dir, f"{tag}_wet.rpp")
    wet_wav = os.path.join(work_dir, f"{tag}_wet.wav")
    with open(wet_rpp, "w") as f:
        f.write(make_render_rpp(probe_wav, wet_wav, fx_chunk, sr, parallel_dry_invert=False, render_1x=render_1x))
    _, wL, wR = render_rpp(wet_rpp, wet_wav)

    null_rpp = os.path.join(work_dir, f"{tag}_null.rpp")
    null_wav = os.path.join(work_dir, f"{tag}_null.wav")
    with open(null_rpp, "w") as f:
        f.write(make_render_rpp(probe_wav, null_wav, fx_chunk, sr, parallel_dry_invert=True, render_1x=render_1x))
    _, nL, nR = render_rpp(null_rpp, null_wav)

    # Half-window must not overlap neighboring impulses (min spacing = 25 ms = 0.025*sr, so half_win = 0.012*sr)
    # Wait: if HQ is uncompensated (1023..2277 smp), 0.012*sr at 48k is 576 smp; use 0.024*sr for imp0? No, for imp0 at 25ms, 1200 smp at 48k is >1139.
    # For imp0_25ms (25ms) and imp1_50ms (50ms), spacing is 25ms; search [center - 11ms .. center + 24ms]? No, use +/- 12 ms for imp0/imp1 (576 smp @ 48k) and +/- 30 ms for imp2..imp5!
    offsets = {}
    for iname, t_s, aL, aR in IMPULSES:
        c = int(round(t_s * sr))
        hw = int(round(0.012 * sr)) if iname in ("imp0_25ms", "imp1_50ms") else int(round(0.030 * sr))
        oL, vL = measure_impulse_offset(wL, c, hw)
        oR, vR = measure_impulse_offset(wR, c, hw)
        offsets[iname] = (oL, vL, oR, vR)

    imp2_L_off, _, _, imp2_R_leak = offsets["imp2_Lonly"]
    _, imp3_L_leak, imp3_R_off, _ = offsets["imp3_Ronly"]

    null_25_pk = max(
        float(np.max(np.abs(nL[int(0.015 * sr):int(0.040 * sr)]))),
        float(np.max(np.abs(nR[int(0.015 * sr):int(0.040 * sr)]))),
    )
    null_3s_pk = max(
        float(np.max(np.abs(nL[int(2.95 * sr):int(3.10 * sr)]))),
        float(np.max(np.abs(nR[int(2.95 * sr):int(3.10 * sr)]))),
    )
    null_all_pk = max(
        float(np.max(np.abs(nL[int(0.015 * sr):int(3.45 * sr)]))),
        float(np.max(np.abs(nR[int(0.015 * sr):int(3.45 * sr)]))),
    )

    ok = True
    for iname, _, aL, aR in IMPULSES:
        oL, vL, oR, vR = offsets[iname]
        if aL > 0 and (abs(oL) > 1 or abs(vL - aL) > 0.01):
            ok = False
        if aR > 0 and (abs(oR) > 1 or abs(vR - aR) > 0.01):
            ok = False
    if db(imp2_R_leak) > -100.0 or db(imp3_L_leak) > -100.0:
        ok = False
    if db(null_all_pk) > -100.0:
        ok = False
    if pdc05 is not None and pdc05 != exp_pdc:
        ok = False

    o0L, _, o0R, _ = offsets["imp0_25ms"]
    o5L, _, o5R, _ = offsets["imp5_3000ms"]
    pdc0_s = f"{pdc0:5d}" if pdc0 is not None else "    -"
    pdc05_s = f"{pdc05:6d}" if pdc05 is not None else "     -"
    verdict = "PASS" if ok else "FAIL"
    print(
        f"{tag:24s} | {exp_pdc:4d} | {pdc0_s} | {pdc05_s} | "
        f"{o0L:+4d}/{o0R:+4d}  | {imp2_L_off:+3d}/{db(imp2_R_leak):6.1f} | "
        f"{imp3_R_off:+3d}/{db(imp3_L_leak):6.1f} | "
        f"{o5L:+4d}/{o5R:+4d}  | {db(null_25_pk):7.1f} dB | {db(null_all_pk):7.1f} dB | {verdict}"
    )
    return ok


def main():
    work_dir = sys.argv[1] if len(sys.argv) > 1 else "/tmp/buzzrig-01host"
    os.makedirs(work_dir, exist_ok=True)
    probes = {}
    for sr in (48000, 44100, 96000):
        p = os.path.join(work_dir, f"probe_{sr}.wav")
        make_probe_wav(p, sr)
        probes[sr] = p
        print(f"Probe {sr} Hz: SHA-256={sha256_file(p)}")

    au_bin = os.path.expanduser("~/Library/Audio/Plug-Ins/Components/BuzzRig.component/Contents/MacOS/BuzzRig")
    vst3_bin = os.path.expanduser("~/Library/Audio/Plug-Ins/VST3/BuzzRig.vst3/Contents/MacOS/BuzzRig")
    print(f"AU   SHA-256={sha256_file(au_bin)}")
    print(f"VST3 SHA-256={sha256_file(vst3_bin)}")

    print("\n1) Saving real AU & VST3 state chunks via REAPER...")
    chunks, specs = generate_saved_chunks(work_dir)
    saved_rpp = os.path.join(work_dir, "all_states_saved.rpp")

    print("2) Querying reported PDC on fresh reopen WITHOUT UI...")
    pdc_map = query_reopened_pdc(work_dir, saved_rpp)

    print("\n3) Rendering Wet (PDC ON) and Parallel Dry Null (PDC ON) in fresh REAPER instances (NO UI)...")
    header = (
        f"{'Case':24s} | {'Exp':>4s} | {'PDC@0':>5s} | {'PDC@.5':>6s} | "
        f"{'25ms(L/R)':>10s} | {'L-on/Rlk':>10s} | {'R-on/Llk':>10s} | "
        f"{'3s(L/R)':>10s} | {'Null@25ms':>10s} | {'NullAll':>10s} | {'Verdict'}"
    )
    print(header)
    print("-" * len(header))

    total = 0
    fails = 0
    # Primary 48 kHz (16 cases)
    for tr_name, fmt_id, fx_name, mode_id, hq, wow, oct_, e48, e44, e96 in specs:
        pdc0 = pdc_map.get(tr_name, {}).get("t0", -1)
        pdc05 = pdc_map.get(tr_name, {}).get("t05", -1)
        total += 1
        if not run_case(work_dir, tr_name, chunks[tr_name], probes[48000], 48000, e48, pdc0, pdc05, render_1x=0):
            fails += 1

    # Extra SR: 44.1 kHz & 96 kHz (8 cases)
    print("-" * len(header))
    for tr_name, fmt_id, fx_name, mode_id, hq, wow, oct_, e48, e44, e96 in specs:
        if mode_id not in ("live_dry", "hq_wow_oct"):
            continue
        for sr, exp in ((44100, e44), (96000, e96)):
            total += 1
            if not run_case(work_dir, f"{tr_name}_{sr//1000}k", chunks[tr_name], probes[sr], sr, exp, None, None, render_1x=0):
                fails += 1

    # Extra 1x realtime offline check (4 cases)
    print("-" * len(header))
    for tr_name, fmt_id, fx_name, mode_id, hq, wow, oct_, e48, e44, e96 in specs:
        if mode_id not in ("live_dry", "hq_dry"):
            continue
        total += 1
        if not run_case(work_dir, f"{tr_name}_1x", chunks[tr_name], probes[48000], 48000, e48, None, None, render_1x=2):
            fails += 1

    print(f"\nSUMMARY: {total - fails}/{total} PASS, {fails} FAIL")
    return 0 if fails == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
