"""08-key-host · installed AU and VST3 BuzzRig in REAPER (separate -newinst process, no UI): External Key via a 3/4 send.

    uv run --with numpy python3 docs/gojira-measurements/v3/iterations/08-key-host-host.py WORKDIR

Builds a template project with REAPER itself (so the saved plug-in chunks are REAPER's own), then writes render projects:
KEY track (Key audio, no master send) --send to channels 3/4--> DUT track (4 channels, BuzzRig) -> master.
Checks (limits fixed before the first run):
  H1 studio_key      gain(t) = out/main follows a reference KeyGate driven by the Key within 0.02 (a 1-sample PDC error = 0.055)
  H2 studio_keysilent connected silent Key keeps Main closed: <= -58 dB re input after 1 s
  H3 studio_nokey    2-channel DUT, no send, DEFAULT detector: DI detector, out = main * KeyGate(main) within 2e-3
  H4 studio_default_keysilent  default detector (Internal) ignores a connected silent Key: same as H3
  info keymode_nokey Key-Input selected on a 2-channel track with nothing routed (reported, not a pass/fail:
                     AU hosts feed the enabled Key bus with silence = "connected silence", VST3 leaves the bus off)
Run 1 of this script found AU H3 failing with the original default detector (Key-Input): the unrouted AU Key bus
muted Main by 60 dB. The default was changed to Internal (DI); H3/H4 are unchanged in substance.
  H5 legacy null     kgOn=0: output with a loud Key send == output without Key, max |diff| <= 1e-6
"""
import math
import os
import re
import struct
import subprocess
import sys
import time
import numpy as np

REAPER_BIN = "/Applications/REAPER.app/Contents/MacOS/REAPER"
SR = 48000
DUR = 4.0
FORMATS = [("AU", "AU: BuzzRig (BuzzOuter)"), ("VST3", "VST3: BuzzRig (BuzzOuter)")]
BASE = {"Input Gain": 0.5, "Output Gain": 0.5, "Stereo Input": 1.0, "Noise Gate": 0.0, "Transpose": 0.5,
        "Pitch HQ (Ultra)": 0.0, "Pitch Section": 1.0, "Pre-FX Section": 0.0, "Amp Section": 0.0, "EQ Section": 0.0,
        "Cab Section": 0.0, "Post-FX Section": 0.0, "WOW On": 0.0, "OCT On": 0.0, "Chug": 0.0, "Doubler": 0.0}
PARAMSETS = {
    "studio": {"Studio Gate": 1.0},                                  # default detector (Internal)
    "studio_key": {"Studio Gate": 1.0, "Gate Detector": 1.0},        # Key-Input selected explicitly
    "legacy": {"Studio Gate": 0.0},
}
# (case, paramset, track channels, main signal, key signal or None)
CASES = [
    ("studio_key", "studio_key", 4, "tone", "bursts"),
    ("studio_keysilent", "studio_key", 4, "tone", "silent"),
    ("studio_nokey", "studio", 2, "bursts", None),
    ("studio_default_keysilent", "studio", 4, "bursts", "silent"),
    ("keymode_nokey", "studio_key", 2, "bursts", None),
    ("legacy_key", "legacy", 4, "tone", "bursts"),
    ("legacy_nokey", "legacy", 2, "tone", None),
]


def write_wav(path, sig):
    inter = np.empty(len(sig) * 2, dtype="<f4"); inter[0::2] = sig; inter[1::2] = sig
    d = inter.tobytes()
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + len(d)) + b"WAVE" + b"fmt " + struct.pack("<IHHIIHH", 16, 3, 2, SR, SR * 8, 8, 32)
                + b"data" + struct.pack("<I", len(d)) + d)


def read_wav(path):
    raw = open(path, "rb").read(); pos = 12; fmt = data = None
    while pos < len(raw):
        cid = raw[pos:pos + 4]; csz = struct.unpack("<I", raw[pos + 4:pos + 8])[0]
        if cid == b"fmt ": fmt = struct.unpack("<HHIIHH", raw[pos + 8:pos + 24])
        elif cid == b"data": data = raw[pos + 8:pos + 8 + csz]
        pos += 8 + csz + (csz & 1)
    assert fmt[0] == 3 and fmt[5] == 32, fmt
    return np.frombuffer(data, dtype="<f4").reshape(-1, fmt[1])[:, 0].astype(np.float64)


def signals():
    n = int(SR * DUR); t = np.arange(n) / SR
    tone = (0.1 * np.sin(2 * np.pi * 220 * t)).astype(np.float32)
    on = np.zeros(n, bool)
    for a, b in ((0.5, 0.505), (1.0, 1.02), (1.5, 1.6), (2.5, 2.512)):
        on |= (t >= a) & (t < b)
    burst = (0.1 * np.sin(2 * np.pi * 1000 * t) * on).astype(np.float32)
    return {"tone": tone, "bursts": burst, "silent": np.zeros(n, np.float32)}


def key_gate_reference(x, thr_db=-42.0, rel_ms=25.0, hold_ms=12.0, range_db=-60.0, hpf=120.0):
    """float32-faithful port of buzzrig::KeyGate (mono sent to both inputs, parameters constant)."""
    f32 = np.float32
    thr = f32(10 ** (thr_db / 20)); close = f32(thr * f32(10 ** (-4.5 / 20)))
    att = f32(1.0 / (SR * 0.375 * 0.001)); rel = f32(1.0 / (SR * rel_ms * 0.001))
    hold = int(round(SR * 0.001 * hold_ms)); floor = f32(10 ** (range_db / 20))
    g = math.tan(math.pi * hpf / SR); k = f32(g / (1 + g))
    state = f32(0); opn = False; below = 0; openness = f32(0)
    out = np.empty(len(x), np.float32)
    for i, v in enumerate(x.astype(np.float32)):
        vv = f32(k * (v - state)); low = f32(vv + state); state = f32(low + vv)
        if abs(state) < 1e-20: state = f32(0)
        peak = abs(f32(v - low))
        if peak >= thr: opn = True; below = 0
        elif opn:
            if peak >= close: below = 0
            elif below >= hold: opn = False
            else: below += 1
        openness = f32(min(1.0, max(0.0, openness + (att if opn else -rel))))
        out[i] = f32(floor + f32(1 - floor) * openness)
    return out


def run_reaper_lua(args, done_file, timeout=40):
    if os.path.exists(done_file): os.remove(done_file)
    p = subprocess.Popen([REAPER_BIN, "-newinst", "-nosplash"] + args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    t0 = time.time()
    while not os.path.exists(done_file) and time.time() - t0 < timeout: time.sleep(0.1)
    p.terminate()
    try: p.wait(timeout=3)
    except subprocess.TimeoutExpired: p.kill(); p.wait(timeout=3)
    if not os.path.exists(done_file): raise RuntimeError("REAPER Lua timed out")
    return open(done_file).read()


def template(work):
    saved = os.path.join(work, "template.rpp"); done = os.path.join(work, "template_done.txt")
    lua = ['local log = {}', 'local function setp(tr, fx, name, v)',
           '  for i = 0, reaper.TrackFX_GetNumParams(tr, fx) - 1 do',
           '    local _, nm = reaper.TrackFX_GetParamName(tr, fx, i, "")',
           '    if nm == name then reaper.TrackFX_SetParamNormalized(tr, fx, i, v); return end',
           '  end', '  log[#log+1] = "MISSING_PARAM " .. name', 'end']
    names = []
    for fid, fx in FORMATS:
        for ps, extra in PARAMSETS.items():
            name = f"{fid}_{ps}"; names.append(name)
            vals = dict(BASE); vals.update(extra)
            lua += ['do', '  reaper.InsertTrackAtIndex(reaper.CountTracks(0), false)',
                    '  local tr = reaper.GetTrack(0, reaper.CountTracks(0) - 1)',
                    f'  reaper.GetSetMediaTrackInfo_String(tr, "P_NAME", "{name}", true)',
                    '  reaper.SetMediaTrackInfo_Value(tr, "I_NCHAN", 4)',
                    f'  local fx = reaper.TrackFX_AddByName(tr, "{fx}", false, -1)',
                    f'  if fx < 0 then log[#log+1] = "ADD_FAIL {name}" end',
                    f'  local _, ni, no = reaper.TrackFX_GetIOSize(tr, fx); log[#log+1] = "PINS {name} in=" .. tostring(ni) .. " out=" .. tostring(no)']
            lua += [f'  setp(tr, fx, "{k}", {v})' for k, v in vals.items()] + ['end']
    lua += [f'reaper.Main_SaveProjectEx(0, "{saved}", 0)', f'local fh = io.open("{done}", "w")',
            'fh:write(table.concat(log, "\\n") .. "\\nOK\\n")', 'fh:close()']
    p = os.path.join(work, "template.lua"); open(p, "w").write("\n".join(lua) + "\n")
    out = run_reaper_lua(["-new", p], done)
    if "MISSING_PARAM" in out or "ADD_FAIL" in out: raise RuntimeError(out)
    txt = open(saved, errors="replace").read().replace("\r\n", "\n"); chunks = {}
    for part in txt.split("  <TRACK ")[1:]:
        m = re.search(r'^\s*NAME\s+(?:"([^"]+)"|(\S+))', part, re.MULTILINE)
        f = re.search(r'(    <FXCHAIN\b.*?\n    >)', part, re.DOTALL)
        if m and f: chunks[m.group(1) or m.group(2)] = f.group(1)
    return chunks, [l for l in out.splitlines() if l.startswith("PINS")]


def item(wav):
    return f'''    <ITEM
      POSITION 0
      LENGTH {DUR:.3f}
      FADEIN 1 0 0 1 0 0 0
      FADEOUT 1 0 0 1 0 0 0
      VOLPAN 1 0 1 -1
      <SOURCE WAVE
        FILE "{wav}"
      >
    >
'''


def project(out_wav, fx_chunk, nch, main_wav, key_wav):
    key = ""
    recv = ""
    if key_wav:
        key = f'''  <TRACK {{A1B2C3D4-0002-4000-8000-000000000002}}
    NAME "KEY"
    NCHAN 2
    MAINSEND 0 0
{item(key_wav)}  >
'''
        recv = "    AUXRECV 0 0 1 0 0 0 0 0 2 -1:U 0 -1 ''\n"
    return f'''<REAPER_PROJECT 0.1 "7.86/macOS-arm64" 1797680000 0
  SAMPLERATE {SR} 1 0
  RENDER_FILE "{out_wav}"
  RENDER_PATTERN ""
  RENDER_FMT 0 2 {SR}
  RENDER_1X 0
  RENDER_RANGE 1 0 {DUR:.3f} 18 0
  RENDER_RESAMPLE 3 0 1
  RENDER_ADDTOPROJ 0
  RENDER_STEMS 0
  RENDER_DITHER 0
  <RENDER_CFG
    ZXZhdyAAAQ==
  >
  MASTER_NCH 2 2
  MASTER_VOLUME 1 0 -1 -1 1
{key}  <TRACK {{A1B2C3D4-0001-4000-8000-000000000001}}
    NAME "DUT"
    VOLPAN 1 0 -1 -1 1
    NCHAN {nch}
{recv}    FX 1
    MAINSEND 1 0
{fx_chunk}
{item(main_wav)}  >
>
'''


def rms_db(x): return 10 * math.log10(max(1e-30, float(np.mean(x ** 2))))


def main():
    work = os.path.abspath(sys.argv[1]); os.makedirs(work, exist_ok=True)
    sig = signals()
    for k, v in sig.items(): write_wav(os.path.join(work, f"{k}.wav"), v)
    chunks, pins = template(work)
    for p in pins: print("  ", p)
    ref_key = key_gate_reference(sig["bursts"]); ref_main = ref_key  # same bursts drive both references
    results = {}
    t0 = time.time()
    for fid, _ in FORMATS:
        for case, ps, nch, mk, kk in CASES:
            out = os.path.join(work, f"{fid}_{case}.wav"); rpp = os.path.join(work, f"{fid}_{case}.rpp")
            if os.path.exists(out): os.remove(out)
            open(rpp, "w").write(project(out, chunks[f"{fid}_{ps}"], nch, os.path.join(work, f"{mk}.wav"),
                                         os.path.join(work, f"{kk}.wav") if kk else None))
            r = subprocess.run([REAPER_BIN, "-newinst", "-nosplash", "-renderproject", rpp], capture_output=True, text=True, timeout=90)
            if r.returncode != 0 or not os.path.exists(out): raise RuntimeError(f"render failed {fid} {case}: {r.stderr}")
            results[(fid, case)] = read_wav(out)
    n = int(SR * DUR); tone = sig["tone"].astype(np.float64); bursts = sig["bursts"].astype(np.float64)
    fails = 0
    def verdict(name, ok, detail):
        nonlocal fails
        fails += 0 if ok else 1
        print(f"{'PASS' if ok else 'FAIL'}  {name}  [{detail}]")
    for fid, _ in FORMATS:
        y = results[(fid, "studio_key")][:n]
        valid = np.abs(tone) > 0.03
        g = np.where(valid, y / np.where(valid, tone, 1), np.nan)
        err = np.nanmax(np.abs(g[valid] - ref_key.astype(np.float64)[valid]))
        verdict(f"{fid} H1 studio_key follows the Key (gain vs reference KeyGate)", err < 0.02 and np.nanmin(g) < 0.01 and np.nanmax(g) > 0.99,
                f"max |gain err| {err:.5f}, gain {np.nanmin(g):.4f}..{np.nanmax(g):.4f}")
        y = results[(fid, "studio_keysilent")][:n]
        d = rms_db(y[SR:]) - rms_db(tone[SR:])
        verdict(f"{fid} H2 connected silent Key keeps Main closed", d <= -58.0, f"{d:.1f} dB re input")
        y = results[(fid, "studio_nokey")][:n]
        e3 = float(np.max(np.abs(y - bursts * ref_main.astype(np.float64))))
        verdict(f"{fid} H3 no Key send (2-channel track): DI detector", e3 < 2e-3 and float(np.max(np.abs(y))) > 0.05, f"max |err| {e3:.6f}, peak {np.max(np.abs(y)):.3f}")
        y = results[(fid, "studio_default_keysilent")][:n]
        e4 = float(np.max(np.abs(y - bursts * ref_main.astype(np.float64))))
        verdict(f"{fid} H4 default detector ignores a connected silent Key", e4 < 2e-3 and float(np.max(np.abs(y))) > 0.05, f"max |err| {e4:.6f}")
        yk = results[(fid, "keymode_nokey")][:n]
        print(f"INFO  {fid} Key-Input selected, nothing routed (2-channel track): output peak {np.max(np.abs(yk)):.4f} "
              f"({'Main muted: Key bus enabled with silence' if np.max(np.abs(yk)) < 0.01 else 'DI fallback active'})")
        diff = float(np.max(np.abs(results[(fid, "legacy_key")] - results[(fid, "legacy_nokey")])))
        verdict(f"{fid} H5 kgOn=0: loud Key send changes nothing", diff <= 1e-6 and float(np.max(np.abs(results[(fid, 'legacy_key')]))) > 0.05, f"max |diff| {diff:.2e}")
    print(f"{'ALL PASS' if fails == 0 else str(fails) + ' FAIL'}  ({time.time() - t0:.0f} s)")
    sys.exit(1 if fails else 0)


main()
