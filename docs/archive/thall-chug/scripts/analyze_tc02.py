#!/usr/bin/env python3
"""Analyze all TC-02 captures (Thall Amp + BuzzRig), generate CSVs and loudness-matched listening copies.

Uses pure Python stdlib only (custom RIFF WAV parser supporting PCM 16/24/32-bit and IEEE float 32/64-bit).
Compiles a small C++ helper in /tmp/tc02_dsp for fast exact DFT, 7-band zero-phase Butterworth RMS,
and onset-aligned attack/body metrics.
"""
import csv
import hashlib
import math
import os
import struct
import subprocess
import sys
import wave
from pathlib import Path

SR = 48000
BASE = Path(__file__).resolve().parent.parent
INPUTS = BASE / "inputs"
RAW = BASE / "raw"
PROBES = RAW / "probes"
LISTEN = BASE / "listening"

CPP_SRC = r"""
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

static constexpr double kPi = 3.14159265358979323846;

struct WavData {
    int sr = 0;
    int ch = 0;
    int fmt = 0;
    int bits = 0;
    std::vector<double> ch0;
    std::vector<double> ch1;
    bool hasNanInf = false;
};

static bool readWav(const std::string& path, WavData& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    f.seekg(0, std::ios::end);
    size_t sz = (size_t)f.tellg();
    f.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(sz);
    if (!f.read((char*)buf.data(), (std::streamsize)sz)) return false;
    if (sz < 12 || std::memcmp(buf.data(), "RIFF", 4) != 0 || std::memcmp(buf.data()+8, "WAVE", 4) != 0)
        return false;
    size_t pos = 12;
    uint16_t af = 0, ch = 0, ba = 0, bits = 0;
    uint32_t sr = 0;
    const uint8_t* pcm = nullptr;
    size_t pcmLen = 0;
    while (pos + 8 <= sz) {
        char id[5] = {};
        std::memcpy(id, buf.data() + pos, 4);
        uint32_t csz = 0;
        std::memcpy(&csz, buf.data() + pos + 4, 4);
        pos += 8;
        if (pos + csz > sz) break;
        if (std::strcmp(id, "fmt ") == 0 && csz >= 16) {
            std::memcpy(&af, buf.data() + pos, 2);
            std::memcpy(&ch, buf.data() + pos + 2, 2);
            std::memcpy(&sr, buf.data() + pos + 4, 4);
            std::memcpy(&ba, buf.data() + pos + 12, 2);
            std::memcpy(&bits, buf.data() + pos + 14, 2);
        } else if (std::strcmp(id, "data") == 0) {
            pcm = buf.data() + pos;
            pcmLen = csz;
            break;
        }
        pos += csz + (csz & 1);
    }
    if (!pcm || ch == 0 || ba == 0) return false;
    size_t n = pcmLen / ba;
    out.sr = (int)sr;
    out.ch = (int)ch;
    out.fmt = (int)af;
    out.bits = (int)bits;
    out.ch0.resize(n);
    if (ch > 1) out.ch1.resize(n);
    int sw = bits / 8;
    for (size_t i = 0; i < n; ++i) {
        for (int c = 0; c < std::min((int)ch, 2); ++c) {
            const uint8_t* p = pcm + i * ba + c * sw;
            double v = 0.0;
            if (af == 1 && bits == 16) {
                int16_t s; std::memcpy(&s, p, 2); v = s / 32768.0;
            } else if (af == 1 && bits == 24) {
                int32_t s = (int32_t)p[0] | ((int32_t)p[1] << 8) | ((int32_t)p[2] << 16);
                if (s & 0x800000) s |= 0xFF000000;
                v = s / 8388608.0;
            } else if (af == 1 && bits == 32) {
                int32_t s; std::memcpy(&s, p, 4); v = s / 2147483648.0;
            } else if (af == 3 && bits == 32) {
                float s; std::memcpy(&s, p, 4); v = s;
            } else if (af == 3 && bits == 64) {
                double s; std::memcpy(&s, p, 8); v = s;
            } else {
                return false;
            }
            if (!std::isfinite(v)) { out.hasNanInf = true; v = 0.0; }
            if (c == 0) out.ch0[i] = v;
            else out.ch1[i] = v;
        }
    }
    return true;
}

static double db(double v) {
    return 20.0 * std::log10(std::max(1e-12, v));
}

struct Biquad {
    double b0=1, b1=0, b2=0, a1=0, a2=0, z1=0, z2=0;
    void reset() { z1 = z2 = 0.0; }
    void setLP(double sr, double fc, double q=0.7071067811865476) {
        double w = 2.0 * kPi * std::clamp(fc, 10.0, 0.48*sr) / sr;
        double cw = std::cos(w), sw = std::sin(w), al = sw / (2.0 * q);
        double a0 = 1.0 + al;
        b0 = (1.0 - cw) * 0.5 / a0; b1 = (1.0 - cw) / a0; b2 = b0;
        a1 = -2.0 * cw / a0; a2 = (1.0 - al) / a0;
    }
    void setHP(double sr, double fc, double q=0.7071067811865476) {
        double w = 2.0 * kPi * std::clamp(fc, 10.0, 0.48*sr) / sr;
        double cw = std::cos(w), sw = std::sin(w), al = sw / (2.0 * q);
        double a0 = 1.0 + al;
        b0 = (1.0 + cw) * 0.5 / a0; b1 = -(1.0 + cw) / a0; b2 = b0;
        a1 = -2.0 * cw / a0; a2 = (1.0 - al) / a0;
    }
    double proc(double x) {
        double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

static std::vector<double> bandpass(const std::vector<double>& x, int sr, double fLo, double fHi) {
    std::vector<double> y = x;
    if (fLo > 0.0) {
        Biquad hp1, hp2;
        hp1.setHP(sr, fLo, 0.54119610);
        hp2.setHP(sr, fLo, 1.30656296);
        for (double& v : y) v = hp2.proc(hp1.proc(v));
    }
    if (fHi > 0.0 && fHi < 0.47 * sr) {
        Biquad lp1, lp2;
        lp1.setLP(sr, fHi, 0.54119610);
        lp2.setLP(sr, fHi, 1.30656296);
        for (double& v : y) v = lp2.proc(lp1.proc(v));
    }
    return y;
}

static double segRmsDb(const std::vector<double>& x, size_t i0, size_t i1) {
    i0 = std::min(i0, x.size()); i1 = std::min(i1, x.size());
    if (i1 <= i0) return -240.0;
    double s2 = 0.0;
    for (size_t i = i0; i < i1; ++i) s2 += x[i] * x[i];
    return db(std::sqrt(s2 / (double)(i1 - i0)));
}

static double segPeakDb(const std::vector<double>& x, size_t i0, size_t i1) {
    i0 = std::min(i0, x.size()); i1 = std::min(i1, x.size());
    double pk = 0.0;
    for (size_t i = i0; i < i1; ++i) pk = std::max(pk, std::abs(x[i]));
    return db(pk);
}

// Windowed exact DFT magnitude (normalized so peak sine amplitude A gives A)
static double toneAmpDb(const std::vector<double>& x, size_t i0, size_t i1, int sr, double freq) {
    size_t n = (i1 > i0 && i1 <= x.size()) ? (i1 - i0) : 0;
    if (n == 0 || freq <= 0.0 || freq >= 0.49 * sr) return -240.0;
    double re = 0.0, im = 0.0, wsum = 0.0;
    double step = 2.0 * kPi * freq / sr;
    for (size_t i = 0; i < n; ++i) {
        double w = 0.5 * (1.0 - std::cos(2.0 * kPi * (double)i / (double)(n - 1)));
        double v = x[i0 + i] * w;
        double ang = step * (double)i;
        re += v * std::cos(ang);
        im -= v * std::sin(ang);
        wsum += w;
    }
    double mag = 2.0 * std::hypot(re, im) / std::max(1e-12, wsum);
    return db(mag);
}

static double medianVal(std::vector<double> v) {
    if (v.empty()) return -240.0;
    std::sort(v.begin(), v.end());
    size_t m = v.size() / 2;
    return (v.size() % 2) ? v[m] : 0.5 * (v[m-1] + v[m]);
}

int main(int argc, char** argv) {
    if (argc < 2) return 1;
    std::string mode = argv[1];
    if (mode == "stats") {
        // stats <wav> [ref_wav_for_diff]
        WavData w;
        if (!readWav(argv[2], w)) return 2;
        double rms = segRmsDb(w.ch0, 0, w.ch0.size());
        double pk = segPeakDb(w.ch0, 0, w.ch0.size());
        double lr = 0.0;
        if (w.ch > 1) {
            for (size_t i = 0; i < w.ch0.size(); ++i) lr = std::max(lr, std::abs(w.ch0[i] - w.ch1[i]));
        }
        int lag = 0;
        if (argc >= 4 && std::string(argv[3]) == "imp") {
            size_t lo = 11500, hi = std::min((size_t)14500, w.ch0.size());
            size_t best = lo; double bv = -1.0;
            for (size_t i = lo; i < hi; ++i) {
                double a = std::abs(w.ch0[i]);
                if (a > bv) { bv = a; best = i; }
            }
            lag = (int)best - 12000;
        }
        std::printf("%d %d %d %d %zu %d %.6e %.4f %.4f %d\n",
                    w.sr, w.ch, w.fmt, w.bits, w.ch0.size(), lag, lr, rms, pk, w.hasNanInf ? 1 : 0);
        return 0;
    }
    if (mode == "diff") {
        // diff <wavA> <wavB> <max_len>
        WavData a, b;
        if (!readWav(argv[2], a) || !readWav(argv[3], b)) return 2;
        size_t n = std::min({a.ch0.size(), b.ch0.size(), (size_t)std::stoull(argv[4])});
        double md = 0.0;
        for (size_t i = 0; i < n; ++i) md = std::max(md, std::abs(a.ch0[i] - b.ch0[i]));
        std::printf("%.8e\n", md);
        return 0;
    }
    if (mode == "tones") {
        // tones <wav> <lag> <seg_start> <seg_end> <freq> ...
        WavData w;
        if (!readWav(argv[2], w)) return 2;
        int lag = std::atoi(argv[3]);
        for (int a = 4; a + 2 < argc; a += 3) {
            size_t i0 = (size_t)std::max(0, std::atoi(argv[a]) + lag);
            size_t i1 = (size_t)std::max(0, std::atoi(argv[a+1]) + lag);
            double f = std::atof(argv[a+2]);
            double rms = segRmsDb(w.ch0, i0, i1);
            double f1 = toneAmpDb(w.ch0, i0, i1, w.sr, f);
            double f2 = toneAmpDb(w.ch0, i0, i1, w.sr, 2.0 * f);
            double f3 = toneAmpDb(w.ch0, i0, i1, w.sr, 3.0 * f);
            double f4 = toneAmpDb(w.ch0, i0, i1, w.sr, 4.0 * f);
            double f5 = toneAmpDb(w.ch0, i0, i1, w.sr, 5.0 * f);
            double hsum2 = 0.0;
            for (double h : {f2, f3, f4, f5}) {
                if (h > -230.0) { double amp = std::pow(10.0, h / 20.0); hsum2 += amp * amp; }
            }
            double fundAmp = std::max(1e-12, std::pow(10.0, f1 / 20.0));
            double thd = 100.0 * std::sqrt(hsum2) / fundAmp;
            std::printf("%.4f %.4f %.4f %.4f %.4f\n", rms, f1, f2 - f1, f3 - f1, thd);
        }
        return 0;
    }
    if (mode == "di") {
        // di <wav> <onset_ref_wav> <lag> <seg_start> <seg_end> ...
        // Band edges: <65, 65-120, 120-250, 250-500, 500-1200, 1200-5000, >5000
        WavData w, ref;
        if (!readWav(argv[2], w) || !readWav(argv[3], ref)) return 2;
        int lag = std::atoi(argv[4]);
        const double lo[7] = {0, 65, 120, 250, 500, 1200, 5000};
        const double hi[7] = {65, 120, 250, 500, 1200, 5000, 0};
        std::vector<std::vector<double>> bands(7);
        for (int b = 0; b < 7; ++b) bands[b] = bandpass(w.ch0, w.sr, lo[b], hi[b]);
        auto bAtk = bandpass(w.ch0, w.sr, 1000.0, 5000.0);
        auto bBody = bandpass(w.ch0, w.sr, 120.0, 250.0);
        auto refHi = bandpass(ref.ch0, ref.sr, 800.0, 6000.0);

        for (int a = 5; a + 1 < argc; a += 2) {
            int rs0 = std::atoi(argv[a]);
            int rs1 = std::atoi(argv[a+1]);
            size_t i0 = (size_t)std::max(0, rs0 + lag);
            size_t i1 = (size_t)std::max(0, rs1 + lag);
            double rms = segRmsDb(w.ch0, i0, i1);
            double pk = segPeakDb(w.ch0, i0, i1);
            double bdb[7];
            for (int b = 0; b < 7; ++b) bdb[b] = segRmsDb(bands[b], i0, i1);

            // Detect onsets from dry ref high-passed envelope (shared across all plugins for apples-to-apples)
            std::vector<int> onsets;
            int hop = w.sr / 200; // 5ms
            int win = w.sr / 100; // 10ms
            int minGap = (int)(0.095 * w.sr);
            std::vector<double> env;
            for (int p = rs0; p + win < rs1; p += hop) {
                double s2 = 0.0;
                for (int k = 0; k < win; ++k) { double v = refHi[p+k]; s2 += v*v; }
                env.push_back(std::sqrt(s2 / win));
            }
            std::vector<double> envSort = env;
            std::sort(envSort.begin(), envSort.end());
            double floorThr = std::max(0.004, envSort.empty() ? 0.0 : envSort[envSort.size() * 75 / 100] * 0.45);
            int lastOn = -minGap;
            for (size_t i = 2; i + 1 < env.size(); ++i) {
                double prev = std::max(env[i-2], env[i-1]);
                double cur = env[i];
                int samplePos = rs0 + (int)i * hop;
                if (samplePos - lastOn >= minGap && cur > floorThr && cur > prev * 1.9) {
                    onsets.push_back(samplePos);
                    lastOn = samplePos;
                }
            }
            std::vector<double> atkVals, bodyVals;
            for (size_t oi = 0; oi < onsets.size(); ++oi) {
                int os0 = onsets[oi] + lag;
                int nextOn = (oi + 1 < onsets.size()) ? (onsets[oi+1] + lag) : (int)i1;
                int aEnd = std::min({os0 + (int)(0.020 * w.sr), nextOn, (int)bAtk.size()});
                int bStart = os0 + (int)(0.020 * w.sr);
                int bEnd = std::min({os0 + (int)(0.100 * w.sr), nextOn, (int)bBody.size()});
                if (aEnd > os0 + 48) atkVals.push_back(segRmsDb(bAtk, (size_t)os0, (size_t)aEnd));
                if (bEnd > bStart + 96) bodyVals.push_back(segRmsDb(bBody, (size_t)bStart, (size_t)bEnd));
            }
            double atkMed = medianVal(atkVals);
            double bodyMed = medianVal(bodyVals);

            // Pause floor: 10th percentile of 50ms RMS frames in segment
            std::vector<double> frms;
            int fwin = w.sr / 20;
            for (size_t p = i0; p + fwin <= std::min(i1, w.ch0.size()); p += fwin) {
                frms.push_back(segRmsDb(w.ch0, p, p + fwin));
            }
            double p10 = -240.0;
            if (!frms.empty()) {
                std::sort(frms.begin(), frms.end());
                p10 = frms[std::min(frms.size()-1, frms.size() / 10)];
            }

            std::printf("%.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %zu %.4f %.4f %.4f\n",
                        rms, pk,
                        bdb[0], bdb[1], bdb[2], bdb[3], bdb[4], bdb[5], bdb[6],
                        onsets.size(), atkMed, bodyMed, p10);
        }
        return 0;
    }
    return 1;
}
"""


def compile_helper() -> Path:
    cpp_path = Path("/tmp/tc02_analyze.cpp")
    bin_path = Path("/tmp/tc02_analyze")
    cpp_path.write_text(CPP_SRC, encoding="utf-8")
    subprocess.run(["clang++", "-O2", "-std=c++17", str(cpp_path), "-o", str(bin_path)], check=True)
    return bin_path


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def run_helper(bin_path: Path, args: list[str]) -> list[str]:
    res = subprocess.run([str(bin_path)] + args, capture_output=True, text=True, check=True)
    return [ln.strip() for ln in res.stdout.splitlines() if ln.strip()]


def read_wav_mono_py(path: Path) -> tuple[int, list[float]]:
    with open(path, "rb") as f:
        data = f.read()
    pos = 12
    fmt = None
    pcm = None
    while pos + 8 <= len(data):
        cid = data[pos:pos + 4]
        csz = struct.unpack_from("<I", data, pos + 4)[0]
        pos += 8
        if cid == b"fmt ":
            fmt = struct.unpack_from("<HHIIHH", data, pos)
        elif cid == b"data":
            pcm = data[pos:pos + csz]
            break
        pos += csz + (csz & 1)
    af, ch, sr, br, ba, bits = fmt
    n = len(pcm) // ba
    out = [0.0] * n
    for i in range(n):
        o = i * ba
        if af == 1 and bits == 24:
            out[i] = int.from_bytes(pcm[o:o + 3], "little", signed=True) / 8388608.0
        elif af == 1 and bits == 16:
            out[i] = struct.unpack_from("<h", pcm, o)[0] / 32768.0
        elif af == 1 and bits == 32:
            out[i] = struct.unpack_from("<i", pcm, o)[0] / 2147483648.0
        elif af == 3 and bits == 32:
            out[i] = struct.unpack_from("<f", pcm, o)[0]
        else:
            raise ValueError(f"Unsupported format {fmt} in {path}")
    return sr, out


def write_mono_24bit_wav(path: Path, samples: list[float], sr: int = SR) -> None:
    buf = bytearray(len(samples) * 3)
    for i, x in enumerate(samples):
        if x > 1.0:
            x = 1.0
        elif x < -1.0:
            x = -1.0
        v = max(-8388608, min(8388607, int(round(x * 8388607.0))))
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


def main() -> None:
    helper = compile_helper()
    LISTEN.mkdir(parents=True, exist_ok=True)

    # Load segments
    tone_segs = []
    di_segs = []
    with open(INPUTS / "segments.csv", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            if r["file"] == "tc02_tones.wav" and r["type"] in ("tone", "gate_probe"):
                # Interior [+50ms, -50ms] steady-state
                tone_segs.append({
                    "type": r["type"],
                    "name": r["name"],
                    "i0": int(r["start_sample"]) + 2400,
                    "i1": int(r["end_sample"]) - 2400,
                    "freq": float(r["freq_hz"]),
                    "level": float(r["level_dbfs"]),
                })
            elif r["file"] == "tc02_di.wav" and r["type"] == "di":
                di_segs.append({
                    "name": r["name"],
                    "i0": int(r["start_sample"]),
                    "i1": int(r["end_sample"]),
                })

    dry_tones = INPUTS / "tc02_tones.wav"
    dry_di = INPUTS / "tc02_di.wav"

    # Build catalog of runs
    runs = []
    for freq_lbl, freq_val, chugs in [
        ("low", 0.0, [0, 100]),
        ("mid", 0.5, [0, 25, 50, 75, 100]),
        ("high", 1.0, [0, 100]),
    ]:
        for c in chugs:
            for p in (1, 2):
                for stim, inp in [("tones", dry_tones), ("di", dry_di)]:
                    fn = RAW / f"thall_f{freq_lbl}_chug{c:03d}_{stim}_p{p}.wav"
                    runs.append({
                        "case_id": f"thall_f{freq_lbl}_chug{c:03d}_{stim}_p{p}",
                        "plugin": "thall",
                        "freq_setting": freq_lbl,
                        "freq_norm": f"{freq_val:.3f}",
                        "chug_pct": c,
                        "gate_norm": "0.000",
                        "shape_power": "1",
                        "pass": p,
                        "stim": stim,
                        "input": inp,
                        "output": fn,
                    })

    # Probes
    for pname, shp, c, g in [
        ("probe_shape0_chug000_gate0", "0", 0, "0.000"),
        ("probe_shape0_chug100_gate0", "0", 100, "0.000"),
        ("probe_shape1_chug000_gate0", "1", 0, "0.000"),
        ("probe_shape1_chug100_gate0", "1", 100, "0.000"),
        ("probe_shape1_chug000_gate292", "1", 0, "0.292"),
        ("probe_shape1_chug100_gate292", "1", 100, "0.292"),
    ]:
        runs.append({
            "case_id": pname,
            "plugin": "thall_probe",
            "freq_setting": "mid",
            "freq_norm": "0.500",
            "chug_pct": c,
            "gate_norm": g,
            "shape_power": shp,
            "pass": 1,
            "stim": "tones",
            "input": dry_tones,
            "output": PROBES / f"{pname}.wav",
        })

    # BuzzRig reference
    for c in [0, 25, 50, 75, 100]:
        passes = (1, 2) if c in (0, 100) else (1,)
        for p in passes:
            for stim, inp in [("tones", dry_tones), ("di", dry_di)]:
                fn = RAW / f"buzzrig_chug{c:03d}_{stim}_p{p}.wav"
                runs.append({
                    "case_id": f"buzzrig_chug{c:03d}_{stim}_p{p}",
                    "plugin": "buzzrig",
                    "freq_setting": "fixed",
                    "freq_norm": "n/a",
                    "chug_pct": c,
                    "gate_norm": "n/a",
                    "shape_power": "n/a",
                    "pass": p,
                    "stim": stim,
                    "input": inp,
                    "output": fn,
                })

    # 1. runs.tsv
    lag_map: dict[tuple[str, str, int], int] = {}
    with open(BASE / "runs.tsv", "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f, delimiter="\t")
        w.writerow(["case_id", "plugin", "freq_setting", "freq_norm", "chug_pct",
                    "gate_norm", "shape_power", "pass", "stimulus", "input_file",
                    "output_file", "channels", "sample_rate", "format", "bits",
                    "n_frames", "latency_samples", "max_lr_diff", "rms_dbfs",
                    "peak_dbfs", "has_nan_inf", "sha256"])
        for r in runs:
            assert r["output"].exists(), f"Missing {r['output']}"
            args = ["stats", str(r["output"])]
            if r["stim"] == "tones":
                args.append("imp")
            line = run_helper(helper, args)[0].split()
            sr, ch, af, bits, nfr, lag, lr, rms, pk, naninf = line
            r["lag"] = int(lag)
            r["sr"] = int(sr)
            r["ch"] = int(ch)
            r["n_frames"] = int(nfr)
            r["rms"] = float(rms)
            r["pk"] = float(pk)
            if r["stim"] == "tones" and r["plugin"] in ("thall", "buzzrig"):
                lag_map[(r["plugin"], r["freq_setting"], r["chug_pct"])] = int(lag)
            w.writerow([
                r["case_id"], r["plugin"], r["freq_setting"], r["freq_norm"],
                r["chug_pct"], r["gate_norm"], r["shape_power"], r["pass"],
                r["stim"], str(r["input"].relative_to(BASE)),
                str(r["output"].relative_to(BASE)), ch, sr, af, bits, nfr,
                lag, lr, rms, pk, naninf, sha256_file(r["output"]),
            ])

    # Dry tones baseline
    tone_args = []
    for s in tone_segs:
        tone_args += [str(s["i0"]), str(s["i1"]), f"{s['freq']:.4f}"]
    dry_tone_res = [[float(x) for x in ln.split()] for ln in run_helper(helper, ["tones", str(dry_tones), "0"] + tone_args)]

    # 2. tones-metrics.csv
    tone_groups = []
    for freq_lbl in ("low", "mid", "high"):
        chugs = [0, 25, 50, 75, 100] if freq_lbl == "mid" else [0, 100]
        for c in chugs:
            p1 = RAW / f"thall_f{freq_lbl}_chug{c:03d}_tones_p1.wav"
            p2 = RAW / f"thall_f{freq_lbl}_chug{c:03d}_tones_p2.wav"
            tone_groups.append(("thall", freq_lbl, c, "0.000", "1", p1, p2, lag_map[("thall", freq_lbl, c)]))
    for pname, shp, c, g in [
        ("probe_shape0_chug000_gate0", "0", 0, "0.000"),
        ("probe_shape0_chug100_gate0", "0", 100, "0.000"),
        ("probe_shape1_chug000_gate292", "1", 0, "0.292"),
        ("probe_shape1_chug100_gate292", "1", 100, "0.292"),
    ]:
        p1 = PROBES / f"{pname}.wav"
        tone_groups.append(("thall_probe", "mid", c, g, shp, p1, None, 0))
    for c in [0, 25, 50, 75, 100]:
        p1 = RAW / f"buzzrig_chug{c:03d}_tones_p1.wav"
        p2 = RAW / f"buzzrig_chug{c:03d}_tones_p2.wav"
        if not p2.exists():
            p2 = None
        tone_groups.append(("buzzrig", "fixed", c, "n/a", "n/a", p1, p2, lag_map[("buzzrig", "fixed", c)]))

    tone_data: dict[tuple[str, str, int, str, str], list[list[float]]] = {}
    tone_repeat_max: dict[tuple[str, str, int], float] = {}
    tone_p2_data: dict[tuple[str, str, int], list[list[float]]] = {}
    for plug, fl, c, g, shp, p1, p2, lag in tone_groups:
        res1 = [[float(x) for x in ln.split()] for ln in run_helper(helper, ["tones", str(p1), str(lag)] + tone_args)]
        tone_data[(plug, fl, c, g, shp)] = res1
        if p2 is not None:
            res2 = [[float(x) for x in ln.split()] for ln in run_helper(helper, ["tones", str(p2), str(lag)] + tone_args)]
            tone_p2_data[(plug, fl, c)] = res2
            md = float(run_helper(helper, ["diff", str(p1), str(p2), "1368000"])[0])
            tone_repeat_max[(plug, fl, c)] = md

    # Lookup for level_dep_db = delta_fund(-6) - delta_fund(-36)
    def get_base_key(plug, fl, g, shp):
        if plug == "thall":
            return ("thall", fl, 0, "0.000", "1")
        if plug == "buzzrig":
            return ("buzzrig", "fixed", 0, "n/a", "n/a")
        return ("thall_probe", fl, 0, g, shp)

    tone_rows = []
    for plug, fl, c, g, shp, p1, p2, lag in tone_groups:
        res1 = tone_data[(plug, fl, c, g, shp)]
        res0 = tone_data[get_base_key(plug, fl, g, shp)]
        res2 = tone_p2_data.get((plug, fl, c))
        rmax = tone_repeat_max.get((plug, fl, c), 0.0)

        # Compute delta_fund_vs_chug0 per (freq, level)
        df_map = {}
        for idx, s in enumerate(tone_segs):
            if s["type"] == "tone":
                df_map[(s["freq"], s["level"])] = res1[idx][1] - res0[idx][1]

        for idx, s in enumerate(tone_segs):
            rms1, f1, h2, h3, thd = res1[idx]
            rms0, f0 = res0[idx][0], res0[idx][1]
            dr_in = rms1 - dry_tone_res[idx][0]
            dr_0 = rms1 - rms0
            df_0 = f1 - f0
            rms2 = res2[idx][0] if res2 else rms1
            rep_db = abs(rms1 - rms2) if res2 else 0.0
            ldep = ""
            if s["type"] == "tone":
                ldep = f"{df_map[(s['freq'], -6.0)] - df_map[(s['freq'], -36.0)]:.4f}"

            # Gate flag: compare gain vs input against -18 dBFS (or -12 dBFS for gate_probe)
            gflag = "none"
            if s["type"] == "gate_probe":
                if s["level"] <= -36.0:
                    # Compare against -12 dBFS? No, against Chug=0 neutral linear (dry) for gate_probe
                    if dr_in < -3.0 and (plug == "thall_probe" and g == "0.292" or c == 0):
                        gflag = "gated"
                    elif dr_in < -0.5 and (c == 0 or (plug == "thall_probe" and g == "0.292" and s["level"] <= -48.0)):
                        gflag = "attenuated"
                    elif rms1 < -90.0:
                        gflag = "gated"
            elif s["level"] == -36.0:
                if dr_0 < -3.0 and c == 0:
                    gflag = "gated"
                elif dr_in < -1.0 and c == 0:
                    gflag = "attenuated"

            tone_rows.append([
                plug, fl, c, g, shp, lag,
                s["type"], s["name"], f"{s['freq']:.2f}", f"{s['level']:.1f}",
                f"{rms1:.4f}", f"{rms2:.4f}", f"{rep_db:.6f}", f"{rmax:.6e}",
                f"{f1:.4f}", f"{h2:.4f}", f"{h3:.4f}", f"{thd:.4f}",
                f"{dr_0:.4f}", f"{df_0:.4f}", f"{dr_in:.4f}", ldep, gflag,
            ])

    with open(BASE / "tones-metrics.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["plugin", "freq_setting", "chug_pct", "gate_norm", "shape_power", "latency_samples",
                    "seg_type", "seg_name", "freq_hz", "level_peak_dbfs",
                    "rms_p1_dbfs", "rms_p2_dbfs", "repeat_diff_db", "repeat_max_sample_diff",
                    "fund_dbfs", "h2_dbc", "h3_dbc", "thd_pct",
                    "delta_rms_vs_chug0_db", "delta_fund_vs_chug0_db", "delta_vs_input_db",
                    "level_dep_m6_vs_m36_db", "gate_flag"])
        w.writerows(tone_rows)

    # 3. di-metrics.csv
    di_args = []
    for s in di_segs:
        di_args += [str(s["i0"]), str(s["i1"])]
    dry_di_res = [[float(x) for x in ln.split()] for ln in run_helper(helper, ["di", str(dry_di), str(dry_di), "0"] + di_args)]

    di_groups = []
    for freq_lbl in ("low", "mid", "high"):
        chugs = [0, 25, 50, 75, 100] if freq_lbl == "mid" else [0, 100]
        for c in chugs:
            p1 = RAW / f"thall_f{freq_lbl}_chug{c:03d}_di_p1.wav"
            p2 = RAW / f"thall_f{freq_lbl}_chug{c:03d}_di_p2.wav"
            di_groups.append(("thall", freq_lbl, c, p1, p2, lag_map[("thall", freq_lbl, c)]))
    for c in [0, 25, 50, 75, 100]:
        p1 = RAW / f"buzzrig_chug{c:03d}_di_p1.wav"
        p2 = RAW / f"buzzrig_chug{c:03d}_di_p2.wav"
        if not p2.exists():
            p2 = None
        di_groups.append(("buzzrig", "fixed", c, p1, p2, lag_map[("buzzrig", "fixed", c)]))

    di_data = {}
    di_p2_data = {}
    di_repeat_max = {}
    for plug, fl, c, p1, p2, lag in di_groups:
        di_data[(plug, fl, c)] = [[float(x) for x in ln.split()] for ln in run_helper(helper, ["di", str(p1), str(dry_di), str(lag)] + di_args)]
        if p2 is not None:
            di_p2_data[(plug, fl, c)] = [[float(x) for x in ln.split()] for ln in run_helper(helper, ["di", str(p2), str(dry_di), str(lag)] + di_args)]
            di_repeat_max[(plug, fl, c)] = float(run_helper(helper, ["diff", str(p1), str(p2), "1536000"])[0])

    band_names = ["b_lt65", "b_65_120", "b_120_250", "b_250_500", "b_500_1200", "b_1200_5000", "b_gt5000"]
    di_rows = []
    for plug, fl, c, p1, p2, lag in di_groups:
        res1 = di_data[(plug, fl, c)]
        res0 = di_data[(plug, fl, 0)]
        res2 = di_p2_data.get((plug, fl, c))
        rmax = di_repeat_max.get((plug, fl, c), 0.0)
        for idx, s in enumerate(di_segs):
            v1 = res1[idx]
            v0 = res0[idx]
            rms1, pk1 = v1[0], v1[1]
            rms2 = res2[idx][0] if res2 else rms1
            rep_db = abs(rms1 - rms2) if res2 else 0.0
            crest = pk1 - rms1
            d_rms_0 = rms1 - v0[0]
            bvals = v1[2:9]
            bd = [bvals[k] - v0[2 + k] for k in range(7)]
            n_on = int(v1[9])
            atk, body, p10 = v1[10], v1[11], v1[12]
            d_atk = atk - v0[10] if atk > -200 and v0[10] > -200 else 0.0
            d_body = body - v0[11] if body > -200 and v0[11] > -200 else 0.0
            d_p10 = p10 - v0[12]
            gflag = "gated" if d_p10 < -6.0 else ("attenuated" if d_p10 < -1.5 else "none")
            di_rows.append(
                [plug, fl, c, lag, s["name"], f"{rms1:.4f}", f"{rms2:.4f}", f"{rep_db:.6f}", f"{rmax:.6e}",
                 f"{pk1:.4f}", f"{crest:.4f}", f"{d_rms_0:.4f}"]
                + [f"{x:.4f}" for x in bvals]
                + [f"{x:.4f}" for x in bd]
                + [n_on, f"{atk:.4f}", f"{d_atk:.4f}", f"{body:.4f}", f"{d_body:.4f}",
                   f"{p10:.4f}", f"{d_p10:.4f}", gflag]
            )

    with open(BASE / "di-metrics.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(
            ["plugin", "freq_setting", "chug_pct", "latency_samples", "segment",
             "rms_p1_dbfs", "rms_p2_dbfs", "repeat_diff_db", "repeat_max_sample_diff",
             "peak_dbfs", "crest_db", "delta_rms_vs_chug0_db"]
            + [f"{b}_dbfs" for b in band_names]
            + [f"delta_{b}_vs_chug0_db" for b in band_names]
            + ["onset_count", "atk_1k_5k_dbfs", "delta_atk_vs_chug0_db",
               "body_120_250_dbfs", "delta_body_vs_chug0_db",
               "pause_p10_dbfs", "delta_pause_vs_chug0_db", "gate_flag"]
        )
        w.writerows(di_rows)

    # 4. buzzrig-comparison.csv (Thall mid vs BuzzRig at 25/50/75/100%)
    comp_rows = []
    for c in [25, 50, 75, 100]:
        t_res = tone_data[("thall", "mid", c, "0.000", "1")]
        t_res0 = tone_data[("thall", "mid", 0, "0.000", "1")]
        b_res = tone_data[("buzzrig", "fixed", c, "n/a", "n/a")]
        b_res0 = tone_data[("buzzrig", "fixed", 0, "n/a", "n/a")]
        for idx, s in enumerate(tone_segs):
            if s["type"] != "tone":
                continue
            dt = t_res[idx][1] - t_res0[idx][1]
            db_ = b_res[idx][1] - b_res0[idx][1]
            comp_rows.append(["tone", c, s["name"], f"{s['freq']:.2f}", f"{s['level']:.1f}",
                              f"{dt:.4f}", f"{db_:.4f}", f"{db_ - dt:.4f}"])
        td = di_data[("thall", "mid", c)]
        td0 = di_data[("thall", "mid", 0)]
        bd = di_data[("buzzrig", "fixed", c)]
        bd0 = di_data[("buzzrig", "fixed", 0)]
        for idx, s in enumerate(di_segs):
            dt = td[idx][0] - td0[idx][0]
            db_ = bd[idx][0] - bd0[idx][0]
            comp_rows.append(["di_rms", c, s["name"], "", "", f"{dt:.4f}", f"{db_:.4f}", f"{db_ - dt:.4f}"])
            dt_lo = td[idx][2] - td0[idx][2]
            db_lo = bd[idx][2] - bd0[idx][2]
            comp_rows.append(["di_lt65Hz", c, s["name"], "", "", f"{dt_lo:.4f}", f"{db_lo:.4f}", f"{db_lo - dt_lo:.4f}"])
            dt_lm = td[idx][4] - td0[idx][4]
            db_lm = bd[idx][4] - bd0[idx][4]
            comp_rows.append(["di_120_250Hz", c, s["name"], "", "", f"{dt_lm:.4f}", f"{db_lm:.4f}", f"{db_lm - dt_lm:.4f}"])
            dt_atk = td[idx][10] - td0[idx][10]
            db_atk = bd[idx][10] - bd0[idx][10]
            comp_rows.append(["di_atk_1k_5k", c, s["name"], "", "", f"{dt_atk:.4f}", f"{db_atk:.4f}", f"{db_atk - dt_atk:.4f}"])

    with open(BASE / "buzzrig-comparison.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["domain", "chug_pct", "item", "freq_hz", "level_peak_dbfs",
                    "thall_fmid_delta_db", "buzzrig_delta_db", "diff_buzzrig_minus_thall_db"])
        w.writerows(comp_rows)

    # 5. Loudness-matched listening copies (common active RMS across open_notes+palm_mute+alt_pm_open+fast_16ths)
    listen_specs = [
        ("dry_di_matched.wav", dry_di, 0),
        ("thall_fmid_chug000_matched.wav", RAW / "thall_fmid_chug000_di_p1.wav", 0),
        ("thall_fmid_chug025_matched.wav", RAW / "thall_fmid_chug025_di_p1.wav", 0),
        ("thall_fmid_chug050_matched.wav", RAW / "thall_fmid_chug050_di_p1.wav", 0),
        ("thall_fmid_chug075_matched.wav", RAW / "thall_fmid_chug075_di_p1.wav", 0),
        ("thall_fmid_chug100_matched.wav", RAW / "thall_fmid_chug100_di_p1.wav", 0),
        ("thall_flow_chug100_matched.wav", RAW / "thall_flow_chug100_di_p1.wav", 0),
        ("thall_fhigh_chug100_matched.wav", RAW / "thall_fhigh_chug100_di_p1.wav", 0),
        ("buzzrig_chug000_matched.wav", RAW / "buzzrig_chug000_di_p1.wav", lag_map[("buzzrig", "fixed", 0)]),
        ("buzzrig_chug050_matched.wav", RAW / "buzzrig_chug050_di_p1.wav", lag_map[("buzzrig", "fixed", 50)]),
        ("buzzrig_chug100_matched.wav", RAW / "buzzrig_chug100_di_p1.wav", lag_map[("buzzrig", "fixed", 100)]),
    ]
    active_ranges = [(s["i0"], s["i1"]) for s in di_segs if s["name"] != "pauses"]
    # Trim to dry length (1536000) after lag compensation
    target_n = 1536000
    loaded = []
    max_crest_active = 0.0
    for out_name, src_path, lag in listen_specs:
        sr, samples = read_wav_mono_py(src_path)
        aligned = samples[lag:lag + target_n]
        if len(aligned) < target_n:
            aligned = aligned + [0.0] * (target_n - len(aligned))
        s2 = 0.0
        cnt = 0
        for a, b in active_ranges:
            for v in aligned[a:b]:
                s2 += v * v
            cnt += b - a
        act_rms = math.sqrt(s2 / max(1, cnt))
        pk = max(abs(v) for v in aligned)
        crest = pk / max(1e-12, act_rms)
        max_crest_active = max(max_crest_active, crest)
        loaded.append((out_name, src_path, aligned, act_rms, pk))

    # Choose common target active RMS ensuring peak <= -0.5 dBFS across all copies
    target_rms_db = -20.0
    max_allowed_pk = 10.0 ** (-0.5 / 20.0)
    if (10.0 ** (target_rms_db / 20.0)) * max_crest_active > max_allowed_pk:
        target_rms_db = math.floor(20.0 * math.log10(max_allowed_pk / max_crest_active) * 2.0) / 2.0
    target_rms_lin = 10.0 ** (target_rms_db / 20.0)

    gain_rows = []
    for out_name, src_path, aligned, act_rms, pk in loaded:
        gain = target_rms_lin / max(1e-12, act_rms)
        gain_db = 20.0 * math.log10(gain)
        out_samples = [v * gain for v in aligned]
        out_pk_db = 20.0 * math.log10(max(1e-12, max(abs(v) for v in out_samples)))
        out_path = LISTEN / out_name
        write_mono_24bit_wav(out_path, out_samples, SR)
        gain_rows.append([
            out_name, str(src_path.relative_to(BASE)),
            f"{20*math.log10(max(1e-12, act_rms)):.4f}",
            f"{20*math.log10(max(1e-12, pk)):.4f}",
            f"{gain_db:+.4f}",
            f"{target_rms_db:.2f}",
            f"{out_pk_db:.4f}",
        ])

    with open(LISTEN / "loudness-gains.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["output_file", "source_file", "src_active_rms_dbfs", "src_peak_dbfs",
                    "gain_applied_db", "target_active_rms_dbfs", "out_peak_dbfs"])
        w.writerows(gain_rows)

    print(f"Analysis complete: {len(runs)} runs, {len(tone_rows)} tone rows, {len(di_rows)} DI rows, "
          f"{len(comp_rows)} comparison rows, {len(gain_rows)} listening copies (target active RMS={target_rms_db:.2f} dBFS).")


if __name__ == "__main__":
    main()
