#!/usr/bin/env python3
"""Generate mono 48 kHz 24-bit PCM test stimuli for TC-02 (thall amp Tighten Chug).

Outputs:
  inputs/tc02_tones.wav   - impulse + 10 freqs x 3 levels (-36/-18/-6 dBFS) + 220 Hz gate probe
  inputs/tc02_di.wav      - 5 mono guitar excerpts (open_notes, palm_mute, alt_pm_open, fast_16ths, pauses)
  inputs/segments.csv     - exact sample indices, descriptions, and provenance
"""
import csv
import hashlib
import math
import os
import struct
import wave
from pathlib import Path

SR = 48000
BASE_DIR = Path(__file__).resolve().parent.parent
INPUTS_DIR = BASE_DIR / "inputs"
REF_DI_DIR = BASE_DIR.parent / "v2" / "runs" / "2026-12-19-v2" / "raw" / "reference"

SCALE_24 = 8388607.0  # 2^23 - 1


def write_mono_24bit_wav(path: Path, samples: list[float], sr: int = SR) -> None:
    """Write float samples in [-1, 1] as mono 24-bit signed PCM WAV."""
    buf = bytearray(len(samples) * 3)
    for i, x in enumerate(samples):
        if x > 1.0:
            x = 1.0
        elif x < -1.0:
            x = -1.0
        v = int(round(x * SCALE_24))
        if v > 8388607:
            v = 8388607
        elif v < -8388608:
            v = -8388608
        b = v.to_bytes(3, "little", signed=True)
        o = i * 3
        buf[o] = b[0]
        buf[o + 1] = b[1]
        buf[o + 2] = b[2]
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(3)
        w.setframerate(sr)
        w.writeframes(buf)


def read_wav_mono(path: Path, start_sec: float, end_sec: float) -> list[float]:
    """Read channel 0 of a 16/24/32-bit PCM WAV slice."""
    with wave.open(str(path), "rb") as w:
        ch = w.getnchannels()
        sw = w.getsampwidth()
        sr = w.getframerate()
        n = w.getnframes()
        assert sr == SR, f"Expected {SR} Hz, got {sr} for {path}"
        i0 = max(0, int(round(start_sec * sr)))
        i1 = min(n, int(round(end_sec * sr)))
        w.setpos(i0)
        raw = w.readframes(i1 - i0)
    scale = float(1 << (8 * sw - 1))
    step = ch * sw
    out = [0.0] * (i1 - i0)
    if sw == 3:
        for i in range(i1 - i0):
            o = i * step
            out[i] = int.from_bytes(raw[o:o + 3], "little", signed=True) / scale
    elif sw == 2:
        for i in range(i1 - i0):
            o = i * step
            out[i] = struct.unpack_from("<h", raw, o)[0] / scale
    elif sw == 4:
        for i in range(i1 - i0):
            o = i * step
            out[i] = struct.unpack_from("<i", raw, o)[0] / scale
    else:
        raise ValueError(f"Unsupported sample width {sw}")
    return out


def apply_edge_fades(samples: list[float], fade_sec: float = 0.010) -> list[float]:
    n = len(samples)
    nf = min(n // 2, int(round(fade_sec * SR)))
    if nf <= 0:
        return samples
    out = list(samples)
    for i in range(nf):
        w = 0.5 * (1.0 - math.cos(math.pi * i / nf))
        out[i] *= w
        out[n - 1 - i] *= w
    return out


def make_sine(freq_hz: float, peak_db: float, dur_sec: float, fade_sec: float = 0.005) -> list[float]:
    n = int(round(dur_sec * SR))
    nf = int(round(fade_sec * SR))
    amp = 10.0 ** (peak_db / 20.0)
    two_pi_f = 2.0 * math.pi * freq_hz / SR
    out = [0.0] * n
    for i in range(n):
        env = 1.0
        if i < nf:
            env = 0.5 * (1.0 - math.cos(math.pi * i / nf))
        elif i >= n - nf:
            env = 0.5 * (1.0 - math.cos(math.pi * (n - 1 - i) / nf))
        out[i] = amp * env * math.sin(two_pi_f * i)
    return out


def stats(samples: list[float]) -> tuple[float, float]:
    s2 = 0.0
    pk = 0.0
    for x in samples:
        s2 += x * x
        a = abs(x)
        if a > pk:
            pk = a
    rms_db = 20.0 * math.log10(max(1e-12, math.sqrt(s2 / max(1, len(samples)))))
    pk_db = 20.0 * math.log10(max(1e-12, pk))
    return rms_db, pk_db


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def main() -> None:
    INPUTS_DIR.mkdir(parents=True, exist_ok=True)
    seg_rows: list[list[object]] = []

    # --- 1. tc02_tones.wav ---
    tones: list[float] = []

    def append_seg(buf: list[float], file_name: str, seg_type: str, seg_name: str,
                   data: list[float], freq_hz: str = "", level_db: str = "",
                   src: str = "", src_start: str = "", src_end: str = "", notes: str = "") -> None:
        i0 = len(buf)
        buf.extend(data)
        i1 = len(buf)
        seg_rows.append([file_name, seg_type, seg_name, i0, i1,
                         f"{i0/SR:.6f}", f"{i1/SR:.6f}", freq_hz, level_db,
                         src, src_start, src_end, notes])

    append_seg(tones, "tc02_tones.wav", "silence", "lead_silence", [0.0] * int(0.25 * SR))
    imp = [0.0] * int(0.50 * SR)
    imp[0] = 10.0 ** (-12.0 / 20.0)
    append_seg(tones, "tc02_tones.wav", "impulse", "impulse_-12dBFS", imp,
               level_db="-12", notes="single-sample latency/IR impulse at 0.25s")

    freqs = [41.2, 46.2, 55.0, 65.4, 82.4, 110.0, 185.0, 360.0, 1750.0, 2400.0]
    levels = [-36.0, -18.0, -6.0]
    pause_200 = [0.0] * int(0.20 * SR)

    for lev in levels:
        for f in freqs:
            name = f"tone_{f:.1f}Hz_{int(lev)}dBFS"
            append_seg(tones, "tc02_tones.wav", "tone", name,
                       make_sine(f, lev, 0.60, 0.005),
                       freq_hz=f"{f:.2f}", level_db=f"{lev:.1f}",
                       notes=f"sine peak={lev:.1f}dBFS rms={lev-3.0103:.2f}dBFS")
            append_seg(tones, "tc02_tones.wav", "pause", f"pause_after_{name}", pause_200)

    # Gate-probe block: 220 Hz at -60, -48, -36, -24, -12 dBFS
    for lev in [-60.0, -48.0, -36.0, -24.0, -12.0]:
        name = f"gate_220.0Hz_{int(lev)}dBFS"
        append_seg(tones, "tc02_tones.wav", "gate_probe", name,
                   make_sine(220.0, lev, 0.40, 0.005),
                   freq_hz="220.00", level_db=f"{lev:.1f}",
                   notes=f"gate probe sine peak={lev:.1f}dBFS rms={lev-3.0103:.2f}dBFS")
        append_seg(tones, "tc02_tones.wav", "pause", f"pause_after_{name}", pause_200)

    append_seg(tones, "tc02_tones.wav", "silence", "tail_silence", [0.0] * int(0.75 * SR))

    tones_path = INPUTS_DIR / "tc02_tones.wav"
    write_mono_24bit_wav(tones_path, tones)
    trms, tpk = stats(tones)
    print(f"tc02_tones.wav: {len(tones)} frames ({len(tones)/SR:.3f}s), rms={trms:.2f} dBFS, pk={tpk:.2f} dBFS, sha256={sha256_file(tones_path)}")

    # --- 2. tc02_di.wav ---
    di_specs = [
        ("open_notes",  "di_1_baseline.wav", 5.0, 10.0,  "A01 sustained open/fretted low notes"),
        ("palm_mute",   "di_2_baseline.wav", 16.0, 22.0, "A02 continuous palm mute chugs"),
        ("alt_pm_open", "di_2_baseline.wav", 29.0, 35.0, "A02 alternating palm mute and open hits"),
        ("fast_16ths",  "di_7_baseline.wav", 14.0, 20.0, "B01 fast syncopated 16th-note chugs/riff"),
        ("pauses",      "di_7_baseline.wav", 8.0, 14.0,  "B01 sharp stops, pauses, and muted hits"),
    ]

    di: list[float] = []
    append_seg(di, "tc02_di.wav", "silence", "lead_silence", [0.0] * int(0.50 * SR))
    pad_500 = [0.0] * int(0.50 * SR)
    for seg_name, fname, s0, s1, desc in di_specs:
        src_path = REF_DI_DIR / fname
        clip = apply_edge_fades(read_wav_mono(src_path, s0, s1), 0.010)
        crms, cpk = stats(clip)
        print(f"  DI excerpt {seg_name:12s}: {fname} [{s0:.1f}..{s1:.1f}s] rms={crms:.2f} dBFS pk={cpk:.2f} dBFS")
        append_seg(di, "tc02_di.wav", "di", seg_name, clip,
                   src=fname, src_start=f"{s0:.2f}", src_end=f"{s1:.2f}", notes=desc)
        append_seg(di, "tc02_di.wav", "silence", f"pad_after_{seg_name}", pad_500)

    di_path = INPUTS_DIR / "tc02_di.wav"
    write_mono_24bit_wav(di_path, di)
    drms, dpk = stats(di)
    print(f"tc02_di.wav:    {len(di)} frames ({len(di)/SR:.3f}s), rms={drms:.2f} dBFS, pk={dpk:.2f} dBFS, sha256={sha256_file(di_path)}")

    # --- 3. segments.csv ---
    seg_csv = INPUTS_DIR / "segments.csv"
    with open(seg_csv, "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["file", "type", "name", "start_sample", "end_sample",
                    "start_sec", "end_sec", "freq_hz", "level_dbfs",
                    "source_file", "source_start_sec", "source_end_sec", "notes"])
        w.writerows(seg_rows)
    print(f"segments.csv:   {len(seg_rows)} rows -> {seg_csv}")


if __name__ == "__main__":
    main()
