#!/usr/bin/env python3
"""00e · M2 Archetype Rabea X (Colossus Fuzz) inventory, calibration, on/off pairs, repeatability.

Renders deterministic 48 kHz float32 stereo probes through AU: Archetype Rabea X (Neural DSP)
using isolated REAPER CLI (-newinst -nosplash -renderproject) without touching any open session.
"""
import hashlib
import math
import os
import struct
import subprocess
import sys
import numpy as np

REAPER_BIN = "/Applications/REAPER.app/Contents/MacOS/REAPER"
SR = 48000
DUR_SEC = 5.5
N_SAMPLES = int(SR * DUR_SEC)
IMP_SAMPLE = int(2.0 * SR)  # 2.000 s (after 1.5 s async-init warmup)

# Base section/pedal switches: all OFF, unity I/O, Transpose 0 st
BASE_ALL_OFF = {
    0: 0.5,   # Input Gain = 0.0 dB
    1: 0.5,   # Output Gain = 0.0 dB
    2: 0.0,   # Gate Active = Off
    4: 0.5,   # Transpose = 0 st
    5: 0.0,   # Doubler Active = Off
    7: 0.0,   # Active Synth Section = Off
    55: 0.0,  # Active Pre FX Section = Off
    62: 0.0,  # Twin Blade Comp Active = Off
    67: 0.0,  # Chaos Bed Octaver Active = Off
    68: 0.5,  # Colossus Fuzz Fuzz = 50%
    69: 0.5,  # Colossus Fuzz Level = 50%
    70: 0.0,  # Colossus Fuzz Mode = Vintage (0)
    71: 0.5,  # Colossus Fuzz Bass = 50%
    72: 0.5,  # Colossus Fuzz Treble = 50%
    73: 0.0,  # Colossus Fuzz Active = Off
    79: 0.0,  # Paragon OD Active = Off
    80: 0.0,  # Active Amp Section = Off
    81: 0.0,  # Amp/Cab Linked = Off
    82: 1.0,  # Amp Type = Crunch (indexed 0..2, default 1)
    110: 0.0, # Active Cab Section = Off
    134: 0.0, # Active EQ Section = Off
    168: 0.0, # Active Post FX Section = Off
}

# Param min/max/default for PARMENV header (only param 82 has max=2)
PARAM_RANGE = {82: (0, 2, 1)}

CASES = [
    ("01_bypass_fx", True, {}),
    ("02_dry_all_off_A", False, {}),
    ("03_dry_all_off_B", False, {}),
    ("04_fuzz_off_prefx_on", False, {55: 1.0, 73: 0.0}),
    ("05_fuzz_vintage_iso_A", False, {55: 1.0, 73: 1.0, 70: 0.0}),
    ("06_fuzz_vintage_iso_B", False, {55: 1.0, 73: 1.0, 70: 0.0}),
    ("07_fuzz_modern_iso_A", False, {55: 1.0, 73: 1.0, 70: 1.0}),
    ("08_fuzz_modern_iso_B", False, {55: 1.0, 73: 1.0, 70: 1.0}),
    ("09_amp_cab_fuzz_off", False, {55: 1.0, 73: 0.0, 80: 1.0, 110: 1.0}),
    ("10_amp_cab_fuzz_vintage", False, {55: 1.0, 73: 1.0, 70: 0.0, 80: 1.0, 110: 1.0}),
    ("11_amp_cab_fuzz_modern", False, {55: 1.0, 73: 1.0, 70: 1.0, 80: 1.0, 110: 1.0}),
]


def write_wav_f32(path, L, R, sr=SR):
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
        return sr, arr[:, 0].astype(np.float64), arr[:, 1].astype(np.float64), f"float32/{ch}ch/{sr}"
    elif tag == 1 and bits == 24:
        b = np.frombuffer(data, dtype=np.uint8).reshape(-1, ch, 3)
        v = (b[:, :, 0].astype(np.int32) | (b[:, :, 1].astype(np.int32) << 8) | (b[:, :, 2].astype(np.int32) << 16))
        v = np.where(v >= 0x800000, v - 0x1000000, v) / 8388608.0
        return sr, v[:, 0], v[:, 1], f"pcm24/{ch}ch/{sr}"
    raise ValueError(f"Unsupported WAV format: {fmt}")


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def make_probe(path):
    x = np.zeros(N_SAMPLES, dtype=np.float64)
    # 0.0-1.5s: async DSP init warmup silence
    # 1.5-1.9s: silence (noise floor & DC check)
    # 2.000s (sample 96000): impulse 0.5 (-6.02 dBFS)
    x[IMP_SAMPLE] = 0.5
    def add_tone(t0, t1, freq, db_peak):
        i0, i1 = int(t0 * SR), int(t1 * SR)
        amp = 10.0 ** (db_peak / 20.0)
        seg = amp * np.sin(2.0 * np.pi * freq * np.arange(i1 - i0) / SR)
        fade = int(0.005 * SR)
        seg[:fade] *= np.linspace(0.0, 1.0, fade)
        seg[-fade:] *= np.linspace(1.0, 0.0, fade)
        x[i0:i1] = seg

    add_tone(2.3, 3.0, 1000.0, -24.0)
    add_tone(3.0, 3.7, 1000.0, -12.0)
    add_tone(3.7, 4.4, 200.0, -18.0)
    add_tone(4.4, 5.1, 200.0, -30.0)
    # 5.1-5.5s: silence tail
    write_wav_f32(path, x.astype(np.float32), x.astype(np.float32))
    return x


def make_rpp(in_wav, out_wav, bypass, params):
    merged = dict(BASE_ALL_OFF)
    merged.update(params)
    env_blocks = []
    for pid, val in sorted(merged.items()):
        lo, hi, df = PARAM_RANGE.get(pid, (0, 1, 0.5))
        env_blocks.append(
            f"      <PARMENV {pid}:{pid} {lo} {hi} {df}\n"
            f"        ACT 1 -1\n"
            f"        PT 0 {val:.9g} 1\n"
            f"      >"
        )
    envs_str = "\n".join(env_blocks)
    byp_flag = 1 if bypass else 0
    # ZXZhdyAAAQ== -> 'evaw' + 0x20 (32-bit float) + 0x00 + 0x01
    return f'''<REAPER_PROJECT 0.1 "7.86/macOS-arm64" 1797680000 0
  SAMPLERATE {SR} 1 0
  RENDER_FILE "{out_wav}"
  RENDER_PATTERN ""
  RENDER_FMT 0 2 {SR}
  RENDER_1X 2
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
  <TRACK {{A1B2C3D4-0001-4000-8000-0000000000E0}}
    NAME "Rabea00e"
    VOLPAN 1 0 -1 -1 1
    NCHAN 2
    FX 1
    MAINSEND 1 0
    <FXCHAIN
      SHOW 0
      LASTSEL 0
      DOCKED 0
      BYPASS {byp_flag} 0 0
      <AU "AU: Archetype Rabea X (Neural DSP)" "Neural DSP: Archetype Rabea X" "" 1635085670 1314016600 1313100624
      >
      WAK 0 0
{envs_str}
    >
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
>
'''


def db(x):
    return 20.0 * math.log10(max(abs(x), 1e-12))


def analyze_tone(sig, t0, t1, f0):
    # Use steady middle 0.5 s (24000 samples = integer cycles for both 1000 Hz and 200 Hz!)
    i0 = int((t0 + 0.1) * SR)
    n = 24000
    seg = sig[i0:i0 + n]
    dc = float(np.mean(seg))
    seg_ac = seg - dc
    rms = float(np.sqrt(np.mean(seg_ac ** 2)))
    peak = float(np.max(np.abs(seg_ac)))
    spec = np.abs(np.fft.rfft(seg_ac)) * (2.0 / n)
    bin_hz = SR / n  # 2.0 Hz/bin
    k1 = int(round(f0 / bin_hz))
    h1 = float(spec[k1])
    hs = []
    for m in range(2, 6):
        km = k1 * m
        hs.append(db(spec[km] / max(h1, 1e-12)) if km < len(spec) else -240.0)
    harm_pwr = sum(float(spec[k1 * m]) ** 2 for m in range(2, 10) if k1 * m < len(spec))
    thd_pct = 100.0 * math.sqrt(harm_pwr) / max(h1, 1e-12)
    return {
        "rms_db": db(rms),
        "peak_db": db(peak),
        "h1_db": db(h1),
        "h2_dbc": hs[0],
        "h3_dbc": hs[1],
        "h4_dbc": hs[2],
        "h5_dbc": hs[3],
        "thd_pct": thd_pct,
        "dc": dc,
    }


def main():
    work_dir = sys.argv[1] if len(sys.argv) > 1 else "/tmp/buzzrig-00e"
    os.makedirs(work_dir, exist_ok=True)
    probe_path = os.path.join(work_dir, "00e_probe.wav")
    make_probe(probe_path)
    probe_sha = sha256_file(probe_path)
    print(f"Probe: {probe_path} SHA-256={probe_sha}")

    signals = {}
    metrics_rows = []

    for name, bypass, params in CASES:
        rpp_path = os.path.join(work_dir, f"{name}.rpp")
        out_path = os.path.join(work_dir, f"{name}.wav")
        if os.path.exists(out_path):
            os.remove(out_path)
        with open(rpp_path, "w") as f:
            f.write(make_rpp(probe_path, out_path, bypass, params))
        cmd = [REAPER_BIN, "-newinst", "-nosplash", "-renderproject", rpp_path]
        res = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
        if res.returncode != 0 or not os.path.exists(out_path):
            print(f"ERROR rendering {name}: rc={res.returncode}\n{res.stderr}", file=sys.stderr)
            sys.exit(1)
        sr, L, R, fmt_str = read_wav(out_path)
        signals[name] = (L, R)

        # Silence segment (1.5..1.9s, after 1.5s warmup)
        sil = L[int(1.5 * SR):int(1.9 * SR)]
        sil_dc = float(np.mean(sil))
        sil_rms = float(np.sqrt(np.mean((sil - sil_dc) ** 2)))
        # Impulse segment (around IMP_SAMPLE)
        imp_win = L[IMP_SAMPLE - 2000:IMP_SAMPLE + 2000]
        imp_idx = int(np.argmax(np.abs(imp_win)))
        imp_offset = (IMP_SAMPLE - 2000 + imp_idx) - IMP_SAMPLE
        imp_val = float(imp_win[imp_idx])
        # L-R diff (post-warmup)
        lr_diff = float(np.max(np.abs(L[int(1.5 * SR):] - R[int(1.5 * SR):])))
        # Tones
        t1k_m24 = analyze_tone(L, 2.3, 3.0, 1000.0)
        t1k_m12 = analyze_tone(L, 3.0, 3.7, 1000.0)
        t200_m18 = analyze_tone(L, 3.7, 4.4, 200.0)
        t200_m30 = analyze_tone(L, 4.4, 5.1, 200.0)

        row = {
            "case": name,
            "fmt": fmt_str,
            "n": len(L),
            "sil_rms_db": db(sil_rms),
            "sil_dc": sil_dc,
            "imp_offset": imp_offset,
            "imp_val": imp_val,
            "lr_max_diff": lr_diff,
            "g1k_m24_db": t1k_m24["h1_db"] - (-24.0),
            "thd1k_m24": t1k_m24["thd_pct"],
            "h2_1k_m24": t1k_m24["h2_dbc"],
            "h3_1k_m24": t1k_m24["h3_dbc"],
            "g1k_m12_db": t1k_m12["h1_db"] - (-12.0),
            "thd1k_m12": t1k_m12["thd_pct"],
            "h2_1k_m12": t1k_m12["h2_dbc"],
            "h3_1k_m12": t1k_m12["h3_dbc"],
            "rms200_m18": t200_m18["rms_db"],
            "thd200_m18": t200_m18["thd_pct"],
            "h2_200_m18": t200_m18["h2_dbc"],
            "h3_200_m18": t200_m18["h3_dbc"],
            "rms200_m30": t200_m30["rms_db"],
            "thd200_m30": t200_m30["thd_pct"],
            "cleanup_db": t200_m18["rms_db"] - t200_m30["rms_db"],
        }
        metrics_rows.append(row)
        print(
            f"{name:24s} | {fmt_str:17s} | sil={row['sil_rms_db']:7.1f} dB dc={sil_dc:+.1e} | "
            f"imp={imp_val:+.4f}@{imp_offset:+d} | 1k@-24: gain={row['g1k_m24_db']:+6.2f} dB THD={row['thd1k_m24']:5.1f}% | "
            f"1k@-12: gain={row['g1k_m12_db']:+6.2f} dB THD={row['thd1k_m12']:5.1f}% H2={row['h2_1k_m12']:+5.1f} H3={row['h3_1k_m12']:+5.1f} | "
            f"200Hz cleanup={row['cleanup_db']:5.2f} dB (THD {row['thd200_m18']:5.1f}%->{row['thd200_m30']:5.1f}%)"
        )

    # Pairwise repeatability & transparency checks
    print("\n--- PAIRWISE CHECKS ---")
    _, inL, _, _ = read_wav(probe_path)
    pairs = [
        ("bypass_vs_input", signals["01_bypass_fx"][0], inL),
        ("dry_all_off_A_vs_input", signals["02_dry_all_off_A"][0], inL),
        ("dry_all_off_A_vs_B", signals["02_dry_all_off_A"][0], signals["03_dry_all_off_B"][0]),
        ("fuzz_off_prefx_on_vs_dry", signals["04_fuzz_off_prefx_on"][0], signals["02_dry_all_off_A"][0]),
        ("vintage_iso_A_vs_B", signals["05_fuzz_vintage_iso_A"][0], signals["06_fuzz_vintage_iso_B"][0]),
        ("modern_iso_A_vs_B", signals["07_fuzz_modern_iso_A"][0], signals["08_fuzz_modern_iso_B"][0]),
        ("vintage_vs_modern_iso", signals["05_fuzz_vintage_iso_A"][0], signals["07_fuzz_modern_iso_A"][0]),
    ]
    i_start = int(1.5 * SR)
    for label, a, b in pairs:
        n = min(len(a), len(b))
        d = a[i_start:n] - b[i_start:n]
        max_d = float(np.max(np.abs(d)))
        rms_d = float(np.sqrt(np.mean(d ** 2)))
        print(f"  {label:28s}: maxDiff={max_d:.3e} ({db(max_d):+7.2f} dBFS), rmsDiff={rms_d:.3e} ({db(rms_d):+7.2f} dBFS)")

    # Save CSV
    csv_path = "docs/gojira-measurements/v3/iterations/00e-rabea-metrics.csv"
    cols = list(metrics_rows[0].keys())
    with open(csv_path, "w") as f:
        f.write(",".join(cols) + "\n")
        for r in metrics_rows:
            f.write(",".join(str(r[c]) for c in cols) + "\n")
    print(f"\nSaved {csv_path}")


if __name__ == "__main__":
    main()
