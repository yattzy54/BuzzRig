#!/usr/bin/env python3
"""Analyze Gojira X V2 Phaser & Chorus reference renders and BuzzRig candidate renders.

Uses Python stdlib + ffmpeg/ffprobe + a cached C++17/Accelerate (vDSP) shared library
compiled on demand into /tmp/buzzrig_mod_lib_<hash>.dylib (no numpy/scipy required).

Usage:
  1. Full V2 sweep -> docs/gojira-measurements/v2/runs/2026-12-19-v2/metrics/modulation-summary.csv:
       python3 docs/gojira-measurements/v2/analyze_modulation.py
  2. Single-file analysis (used for comparing BuzzRig renders before/after calibration):
       python3 docs/gojira-measurements/v2/analyze_modulation.py \\
           --analyze-file <wav> --effect phaser|chorus_noise|chorus_tone|stereo \\
           [--dry <dry_wav>] [--channel L|R|LR] [--rate-hint <hz>] [--fast] [--impulse]
"""
from __future__ import annotations

import argparse
import array
import csv
import ctypes
import hashlib
import json
import math
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
RUN_DIR = ROOT / "runs" / "2026-12-19-v2"
REF_DIR = RUN_DIR / "raw" / "reference"
SYNTH_DIR = ROOT / "inputs" / "synthetic"
METRICS_DIR = RUN_DIR / "metrics"
OUT_CSV = METRICS_DIR / "modulation-summary.csv"

CPP_SOURCE = r"""
#include <Accelerate/Accelerate.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

static void lpf2_inplace(std::vector<float>& x, double sr, double fc) {
    const double w0 = 2.0 * M_PI * std::min(fc, sr * 0.45) / sr;
    const double cw = std::cos(w0), sw = std::sin(w0);
    const double alpha = sw / std::sqrt(2.0);
    const double a0 = 1.0 + alpha;
    const double b0 = ((1.0 - cw) * 0.5) / a0;
    const double b1 = (1.0 - cw) / a0;
    const double b2 = b0;
    const double a1 = (-2.0 * cw) / a0;
    const double a2 = (1.0 - alpha) / a0;
    double z1 = 0.0, z2 = 0.0;
    for (float& v : x) {
        const double d = v;
        const double y = b0 * d + z1;
        z1 = b1 * d - a1 * y + z2;
        z2 = b2 * d - a2 * y;
        v = static_cast<float>(y);
    }
}

static int detect_dry_lag(const float* dry, const float* wet, int n, int max_lag) {
    const int start = std::min(n / 4, 96000);
    const int len = std::min(48000, n - start - max_lag - 1);
    if (len < 1024) return 0;
    int best_lag = 0;
    double best_c = -1.0;
    for (int lag = 0; lag <= max_lag; ++lag) {
        double num = 0.0, ea = 0.0, eb = 0.0;
        for (int i = 0; i < len; ++i) {
            const double d = dry[start + i];
            const double y = wet[start + i + lag];
            num += d * y;
            ea += d * d;
            eb += y * y;
        }
        const double c = std::fabs(num) / std::sqrt(ea * eb + 1e-30);
        if (c > best_c) {
            best_c = c;
            best_lag = lag;
        }
    }
    return best_lag;
}

static float percentile_copy(std::vector<float> v, double p) {
    if (v.empty()) return 0.0f;
    std::sort(v.begin(), v.end());
    const int idx = std::clamp(static_cast<int>(p * (v.size() - 1)), 0, static_cast<int>(v.size() - 1));
    return v[idx];
}

static void fft_lfo_stats(const std::vector<float>& trace, double lfo_fs,
                          double& out_hz, double& out_amp, double& out_h2, double& out_h3,
                          double& out_phase_rad) {
    out_hz = 0.0; out_amp = 0.0; out_h2 = 0.0; out_h3 = 0.0; out_phase_rad = 0.0;
    const int len = static_cast<int>(trace.size());
    if (len < 64) return;
    int log2n = 6;
    while ((1 << log2n) < len && log2n < 15) ++log2n;
    if ((1 << log2n) < len * 2 && log2n < 15) ++log2n; // 2x zero-pad for finer interpolation
    const int M = 1 << log2n;
    const int K = std::min(len, M);

    double mean = 0.0;
    for (int i = 0; i < K; ++i) mean += trace[i];
    mean /= K;

    std::vector<float> re(M, 0.0f), im(M, 0.0f);
    double wsum = 0.0;
    for (int i = 0; i < K; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * i / std::max(1, K - 1));
        re[i] = static_cast<float>((trace[i] - mean) * w);
        wsum += w;
    }

    DSPSplitComplex sc = {re.data(), im.data()};
    FFTSetup setup = vDSP_create_fftsetup(log2n, FFT_RADIX2);
    vDSP_fft_zip(setup, &sc, 1, log2n, FFT_FORWARD);
    vDSP_destroy_fftsetup(setup);

    const double bin_hz = lfo_fs / M;
    const int k_min = std::max(2, static_cast<int>(std::ceil(0.05 / bin_hz)));
    const int k_max = std::min(M / 2 - 2, static_cast<int>(std::floor(20.0 / bin_hz)));
    if (k_max <= k_min) return;

    int bk = k_min;
    double bm = 0.0;
    for (int k = k_min; k <= k_max; ++k) {
        const double mag = std::hypot(static_cast<double>(re[k]), static_cast<double>(im[k]));
        if (mag > bm) { bm = mag; bk = k; }
    }
    if (bm <= 1e-12) return;

    double fk = bk;
    const double ym = std::log(std::hypot(static_cast<double>(re[bk - 1]), static_cast<double>(im[bk - 1])) + 1e-20);
    const double y0 = std::log(bm + 1e-20);
    const double yp = std::log(std::hypot(static_cast<double>(re[bk + 1]), static_cast<double>(im[bk + 1])) + 1e-20);
    const double denom = ym - 2.0 * y0 + yp;
    if (std::fabs(denom) > 1e-12) fk += std::clamp(0.5 * (ym - yp) / denom, -0.5, 0.5);

    out_hz = fk * bin_hz;
    out_amp = (bm * 2.0) / std::max(1.0, wsum);
    out_phase_rad = std::atan2(static_cast<double>(im[bk]), static_cast<double>(re[bk]));

    auto harmonic_mag = [&](int mult) -> double {
        const int kc = static_cast<int>(std::llround(fk * mult));
        if (kc < 1 || kc >= M / 2 - 1) return 0.0;
        double mx = 0.0;
        for (int d = -1; d <= 1; ++d) {
            mx = std::max(mx, std::hypot(static_cast<double>(re[kc + d]), static_cast<double>(im[kc + d])));
        }
        return mx / bm;
    };
    out_h2 = harmonic_mag(2);
    out_h3 = harmonic_mag(3);
}

// out[0..14]:
//  0: dry_lag_smp
//  1: avg_notch_count
//  2: n1_min_hz (p01)
//  3: n1_max_hz (p99)
//  4: n1_depth_med_db
//  5: n2_min_hz (p01)
//  6: n2_max_hz (p99)
//  7: n2_depth_med_db
//  8: n2_n1_ratio_med
//  9: inter_peak_med_db
// 10: lfo_hz (from log(N2))
// 11: lfo_h2
// 12: lfo_h3
// 13: n1_depth_deep_db (p05)
// 14: n2_depth_deep_db (p05)
extern "C" int analyze_phaser(const float* dry, const float* wet, int n, int sr,
                              int log2n, int hop, int welch_avg, double* out) {
    if (n < 8192 || sr < 8000) return -1;
    std::memset(out, 0, sizeof(double) * 15);
    const int max_lag = std::min(150, std::max(80, sr / 300));
    const int dry_lag = detect_dry_lag(dry, wet, n, max_lag);
    out[0] = dry_lag;

    const int Nfft = 1 << log2n;
    const int nBins = Nfft / 2;
    const double bin_hz = static_cast<double>(sr) / Nfft;

    std::vector<float> hann(Nfft);
    for (int i = 0; i < Nfft; ++i)
        hann[i] = 0.5f - 0.5f * std::cosf(2.0f * static_cast<float>(M_PI) * i / (Nfft - 1));

    // 1/24-octave log grid from 60 Hz to 12000 Hz (184 bands)
    const int nBands = 184;
    std::vector<double> band_hz(nBands);
    std::vector<int> b_lo(nBands), b_hi(nBands);
    for (int b = 0; b < nBands; ++b) {
        band_hz[b] = 60.0 * std::pow(2.0, b / 24.0);
        b_lo[b] = std::max(1, static_cast<int>(std::floor(band_hz[b] * std::pow(2.0, -0.5 / 24.0) / bin_hz)));
        b_hi[b] = std::min(nBins - 1, std::max(b_lo[b], static_cast<int>(std::ceil(band_hz[b] * std::pow(2.0, +0.5 / 24.0) / bin_hz))));
    }

    FFTSetup setup = vDSP_create_fftsetup(log2n, FFT_RADIX2);
    std::vector<float> rx(Nfft), ix(Nfft), ry(Nfft), iy(Nfft);
    std::vector<double> sxx(nBins), syxr(nBins), syxi(nBins), b_db(nBands), sm(nBands);

    const int start_smp = std::min(n / 4, static_cast<int>(2.0 * sr)) + dry_lag;
    const int end_smp = std::min(n - Nfft - welch_avg * (Nfft / 4), static_cast<int>(n - 1.0 * sr));
    const int sub_hop = std::max(1, Nfft / 4);

    std::vector<float> n1_hz, n2_hz, n1_db, n2_db, ratios, pk_db;
    std::vector<float> trace_log_n2;
    double sum_count = 0.0;
    int n_frames = 0;

    for (int t0 = start_smp; t0 + Nfft + (welch_avg - 1) * sub_hop < end_smp; t0 += hop) {
        std::fill(sxx.begin(), sxx.end(), 0.0);
        std::fill(syxr.begin(), syxr.end(), 0.0);
        std::fill(syxi.begin(), syxi.end(), 0.0);

        for (int a = 0; a < welch_avg; ++a) {
            const int t = t0 + a * sub_hop;
            for (int i = 0; i < Nfft; ++i) {
                rx[i] = dry[t - dry_lag + i] * hann[i];
                ix[i] = 0.0f;
                ry[i] = wet[t + i] * hann[i];
                iy[i] = 0.0f;
            }
            DSPSplitComplex scx = {rx.data(), ix.data()};
            DSPSplitComplex scy = {ry.data(), iy.data()};
            vDSP_fft_zip(setup, &scx, 1, log2n, FFT_FORWARD);
            vDSP_fft_zip(setup, &scy, 1, log2n, FFT_FORWARD);
            for (int k = 1; k < nBins; ++k) {
                sxx[k] += static_cast<double>(rx[k]) * rx[k] + static_cast<double>(ix[k]) * ix[k];
                syxr[k] += static_cast<double>(ry[k]) * rx[k] + static_cast<double>(iy[k]) * ix[k];
                syxi[k] += static_cast<double>(iy[k]) * rx[k] - static_cast<double>(ry[k]) * ix[k];
            }
        }

        for (int b = 0; b < nBands; ++b) {
            double sx = 0.0, sr_ = 0.0, si_ = 0.0;
            for (int k = b_lo[b]; k <= b_hi[b]; ++k) {
                sx += sxx[k];
                sr_ += syxr[k];
                si_ += syxi[k];
            }
            const double mag = std::hypot(sr_, si_) / (sx + 1e-30);
            b_db[b] = 20.0 * std::log10(std::max(mag, 1e-6));
        }

        sm = b_db;
        for (int b = 1; b < nBands - 1; ++b)
            sm[b] = 0.25 * b_db[b - 1] + 0.5 * b_db[b] + 0.25 * b_db[b + 1];

        // Count distinct notches (< -4 dB, prominence > 3.5 dB within +-12 bands = +-0.5 oct)
        int count = 0;
        for (int b = 2; b < nBands - 2; ++b) {
            if (sm[b] < -4.0 && sm[b] <= sm[b - 1] && sm[b] <= sm[b + 1]) {
                bool ok = true;
                double nmax = -999.0;
                for (int d = -12; d <= 12; ++d) {
                    const int j = b + d;
                    if (j >= 0 && j < nBands) {
                        if (std::abs(d) <= 8 && sm[j] < sm[b]) ok = false;
                        nmax = std::max(nmax, sm[j]);
                    }
                }
                if (ok && (nmax - sm[b]) > 3.5) ++count;
            }
        }
        sum_count += count;

        // Joint paired-notch search: b1 in [60..1400 Hz] (0..109), offset in [48..66] bands (ratio 4.0..6.7)
        int best_b1 = 0, best_b2 = 54;
        double best_score = 1e9;
        for (int b1 = 0; b1 <= 109; ++b1) {
            for (int db = 48; db <= 66; ++db) {
                const int b2 = b1 + db;
                if (b2 >= nBands) continue;
                const double sc = b_db[b1] + b_db[b2];
                if (sc < best_score) {
                    best_score = sc;
                    best_b1 = b1;
                    best_b2 = b2;
                }
            }
        }

        double pmax = -999.0;
        for (int b = best_b1; b <= best_b2; ++b)
            pmax = std::max(pmax, b_db[b]);

        n1_hz.push_back(static_cast<float>(band_hz[best_b1]));
        n2_hz.push_back(static_cast<float>(band_hz[best_b2]));
        n1_db.push_back(static_cast<float>(b_db[best_b1]));
        n2_db.push_back(static_cast<float>(b_db[best_b2]));
        ratios.push_back(static_cast<float>(band_hz[best_b2] / band_hz[best_b1]));
        pk_db.push_back(static_cast<float>(pmax));
        trace_log_n2.push_back(static_cast<float>(std::log(band_hz[best_b2])));
        ++n_frames;
    }
    vDSP_destroy_fftsetup(setup);

    if (n_frames == 0) return -2;
    out[1] = sum_count / n_frames;
    out[2] = percentile_copy(n1_hz, 0.01);
    out[3] = percentile_copy(n1_hz, 0.99);
    out[4] = percentile_copy(n1_db, 0.50);
    out[5] = percentile_copy(n2_hz, 0.01);
    out[6] = percentile_copy(n2_hz, 0.99);
    out[7] = percentile_copy(n2_db, 0.50);
    out[8] = percentile_copy(ratios, 0.50);
    out[9] = percentile_copy(pk_db, 0.50);
    double lfo_hz = 0, lfo_amp = 0, h2 = 0, h3 = 0, ph = 0;
    fft_lfo_stats(trace_log_n2, static_cast<double>(sr) / hop, lfo_hz, lfo_amp, h2, h3, ph);
    out[10] = lfo_hz;
    out[11] = h2;
    out[12] = h3;
    out[13] = percentile_copy(n1_db, 0.05);
    out[14] = percentile_copy(n2_db, 0.05);
    return n_frames;
}

// out[0..15]:
//  0: dry_lag_smp
//  1: g_dry
//  2: wet_dry_rms_ratio
//  3: total_dry_rms_ratio
//  4: g_wet_mean
//  5: g2_over_gw_mean
//  6: tau_min_ms (p01)
//  7: tau_med_ms (p50)
//  8: tau_max_ms (p99)
//  9: base_delay_ms
// 10: mod_depth_ms
// 11: lfo_hz
// 12: lfo_amp_ms
// 13: lfo_h2
// 14: lfo_h3
// 15: lfo_phase_rad
extern "C" int analyze_chorus_noise(const float* dry, const float* wet, int n, int sr, double* out) {
    if (n < 8192 || sr < 8000) return -1;
    std::memset(out, 0, sizeof(double) * 16);

    const int max_dry_lag = std::min(150, std::max(80, sr / 300));
    const int dry_lag = detect_dry_lag(dry, wet, n, max_dry_lag);
    out[0] = dry_lag;

    const int start_smp = std::min(n / 4, static_cast<int>(2.0 * sr)) + dry_lag;
    const int end_smp = std::min(n - 64, static_cast<int>(n - 1.0 * sr));
    if (end_smp <= start_smp + 1024) return -2;

    double num = 0.0, den = 0.0;
    for (int i = start_smp; i < end_smp; ++i) {
        const double d = dry[i - dry_lag];
        const double y = wet[i];
        num += d * y;
        den += d * d;
    }
    const double g_dry = num / (den + 1e-30);
    out[1] = g_dry;

    std::vector<float> dry_lp(n, 0.0f);
    std::vector<float> w_only(n, 0.0f);
    for (int i = 0; i < n; ++i) dry_lp[i] = dry[i];
    for (int i = dry_lag; i < n; ++i) w_only[i] = wet[i] - static_cast<float>(g_dry) * dry[i - dry_lag];

    double w_rms = 0.0, d_rms = 0.0, tot_rms = 0.0;
    for (int i = start_smp; i < end_smp; ++i) {
        const double d = dry[i - dry_lag];
        const double wo = w_only[i];
        const double y = wet[i];
        w_rms += wo * wo;
        d_rms += d * d;
        tot_rms += y * y;
    }
    const double wet_ratio = std::sqrt(w_rms / (d_rms + 1e-30));
    const double tot_ratio = std::sqrt(tot_rms / (d_rms + 1e-30));
    out[2] = wet_ratio;
    out[3] = tot_ratio;

    if (wet_ratio < 0.01) {
        return 0; // essentially dry (e.g., Mix = 0%)
    }

    lpf2_inplace(dry_lp, sr, 3000.0);
    lpf2_inplace(w_only, sr, 3000.0);

    const int M = static_cast<int>(std::llround(0.020 * sr)); // 20 ms max relative lag
    const int win = std::max(64, static_cast<int>(std::llround(0.005 * sr))); // 5 ms window
    const int hop = std::max(64, static_cast<int>(std::llround(0.005 * sr))); // 5 ms hop (~200 Hz LFO fs)
    const int xc_start = std::max(start_smp, dry_lag + M + 4);
    const int xc_end = end_smp - win - 4;
    if (xc_end <= xc_start) return 0;

    std::vector<float> xc(M + 1);
    std::vector<float> taus_all;
    std::vector<float> taus_good;
    double sum_gw = 0.0, sum_g2 = 0.0;
    int n_good = 0;

    for (int t = xc_start; t < xc_end; t += hop) {
        vDSP_conv(dry_lp.data() + t - dry_lag - M, 1, w_only.data() + t, 1, xc.data(), 1, M + 1, win);
        float eW = 0.0f;
        vDSP_svesq(w_only.data() + t, 1, &eW, win);
        if (eW < 1e-12f) continue;

        int b_rel = 1;
        float b_val = 0.0f;
        for (int r = 1; r <= M; ++r) {
            const float v = xc[M - r];
            if (std::fabs(v) > std::fabs(b_val)) { b_val = v; b_rel = r; }
        }
        float frac_rel = static_cast<float>(b_rel);
        if (b_rel > 1 && b_rel < M) {
            const float ym = std::fabs(xc[M - (b_rel - 1)]);
            const float y0 = std::fabs(xc[M - b_rel]);
            const float yp = std::fabs(xc[M - (b_rel + 1)]);
            const float d = ym - 2.0f * y0 + yp;
            if (std::fabs(d) > 1e-12f) frac_rel += std::clamp(0.5f * (ym - yp) / d, -0.5f, 0.5f);
        }
        float eD = 0.0f;
        vDSP_svesq(dry_lp.data() + t - dry_lag - b_rel, 1, &eD, win);
        const float c = b_val / std::sqrt(eW * eD + 1e-20f);
        const float g = b_val / (eD + 1e-20f);
        const float tau_ms = frac_rel * 1000.0f / static_cast<float>(sr);
        taus_all.push_back(tau_ms);

        if (std::fabs(c) > 0.30f) {
            taus_good.push_back(tau_ms);
            sum_gw += g;
            ++n_good;
            const int r2 = static_cast<int>(std::llround(2.0f * frac_rel));
            if (r2 >= 4 && r2 <= M - 2) {
                float bv2 = 0.0f;
                int br2 = r2;
                for (int d = -2; d <= 2; ++d) {
                    const float v = xc[M - (r2 + d)];
                    if (std::fabs(v) > std::fabs(bv2)) { bv2 = v; br2 = r2 + d; }
                }
                float eD2 = 0.0f;
                vDSP_svesq(dry_lp.data() + t - dry_lag - br2, 1, &eD2, win);
                sum_g2 += bv2 / (eD2 + 1e-20f);
            }
        }
    }

    if (n_good > 0) {
        const double gw_mean = sum_gw / n_good;
        const double g2_mean = sum_g2 / n_good;
        out[4] = gw_mean;
        out[5] = (std::fabs(gw_mean) > 1e-6) ? (g2_mean / gw_mean) : 0.0;
        const float p01 = percentile_copy(taus_good, 0.01);
        const float p50 = percentile_copy(taus_good, 0.50);
        const float p99 = percentile_copy(taus_good, 0.99);
        out[6] = p01;
        out[7] = p50;
        out[8] = p99;
        out[9] = 0.5 * (p01 + p99);
        out[10] = 0.5 * (p99 - p01);
    }

    double lfo_hz = 0, lfo_amp = 0, h2 = 0, h3 = 0, ph = 0;
    fft_lfo_stats(taus_all, static_cast<double>(sr) / hop, lfo_hz, lfo_amp, h2, h3, ph);
    out[11] = lfo_hz;
    out[12] = lfo_amp;
    out[13] = h2;
    out[14] = h3;
    out[15] = ph;
    return n_good;
}

// out[0..7]:
//  0: carrier_dbfs
//  1: dom_sb_df_hz
//  2: dom_sb_dbc
//  3: sb2_df_hz
//  4: sb2_dbc
//  5: sb3_df_hz
//  6: sb3_dbc
//  7: total_sb_dbc (energy in +-60 Hz excluding carrier +-0.15 Hz)
extern "C" int analyze_chorus_tone(const float* sig, int n, int sr, double* out) {
    if (n < 65536 || sr < 8000) return -1;
    std::memset(out, 0, sizeof(double) * 8);

    const int start = (n > (1 << 20) + 2 * sr) ? 2 * sr : 0;
    int log2n = 16;
    while (log2n < 20 && (start + (1 << (log2n + 1))) <= n) ++log2n;
    const int N = 1 << log2n;

    std::vector<float> re(N, 0.0f), im(N, 0.0f);
    double wsum = 0.0;
    for (int i = 0; i < N; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * i / (N - 1));
        re[i] = static_cast<float>(sig[start + i] * w);
        wsum += w;
    }

    DSPSplitComplex sc = {re.data(), im.data()};
    FFTSetup setup = vDSP_create_fftsetup(log2n, FFT_RADIX2);
    vDSP_fft_zip(setup, &sc, 1, log2n, FFT_FORWARD);
    vDSP_destroy_fftsetup(setup);

    const double bin_hz = static_cast<double>(sr) / N;
    const int k_car_est = static_cast<int>(std::llround(997.0 / bin_hz));
    int k0 = k_car_est;
    double mag0 = 0.0;
    for (int k = std::max(1, k_car_est - 8); k <= std::min(N / 2 - 2, k_car_est + 8); ++k) {
        const double m = std::hypot(static_cast<double>(re[k]), static_cast<double>(im[k]));
        if (m > mag0) { mag0 = m; k0 = k; }
    }
    if (mag0 <= 1e-20) return -2;

    out[0] = 20.0 * std::log10((mag0 * 2.0) / std::max(1.0, wsum));

    const int k_lo = std::max(2, static_cast<int>(std::floor((997.0 - 60.0) / bin_hz)));
    const int k_hi = std::min(N / 2 - 3, static_cast<int>(std::ceil((997.0 + 60.0) / bin_hz)));
    const int excl = std::max(2, static_cast<int>(std::ceil(0.15 / bin_hz)));

    struct Peak { double df; double dbc; };
    std::vector<Peak> peaks;
    double sb_energy = 0.0;
    for (int k = k_lo; k <= k_hi; ++k) {
        if (std::abs(k - k0) <= excl) continue;
        const double m = std::hypot(static_cast<double>(re[k]), static_cast<double>(im[k]));
        sb_energy += m * m;
        const double mp = std::hypot(static_cast<double>(re[k - 1]), static_cast<double>(im[k - 1]));
        const double mn = std::hypot(static_cast<double>(re[k + 1]), static_cast<double>(im[k + 1]));
        if (m > mp && m > mn && m > mag0 * 0.003) {
            const double ym = std::log(mp + 1e-20);
            const double y0 = std::log(m + 1e-20);
            const double yp = std::log(mn + 1e-20);
            const double d = ym - 2.0 * y0 + yp;
            double fk = k;
            if (std::fabs(d) > 1e-12) fk += std::clamp(0.5 * (ym - yp) / d, -0.5, 0.5);
            peaks.push_back({(fk - k0) * bin_hz, 20.0 * std::log10(m / mag0)});
        }
    }
    std::sort(peaks.begin(), peaks.end(), [](const Peak& a, const Peak& b) { return a.dbc > b.dbc; });
    if (peaks.size() >= 1) { out[1] = peaks[0].df; out[2] = peaks[0].dbc; }
    if (peaks.size() >= 2) { out[3] = peaks[1].df; out[4] = peaks[1].dbc; }
    if (peaks.size() >= 3) { out[5] = peaks[2].df; out[6] = peaks[2].dbc; }
    out[7] = 10.0 * std::log10(std::max(sb_energy, 1e-30) / (mag0 * mag0));
    return static_cast<int>(peaks.size());
}

// out[0..10]:
//  0: rms_l_dbfs
//  1: rms_r_dbfs
//  2: peak_l_dbfs
//  3: peak_r_dbfs
//  4: corr_lr
//  5: nonfinite_count
//  6: imp_dry_ms
//  7: imp_echo1_dt_ms
//  8: imp_echo1_db_rel
//  9: imp_echo1_sign
// 10: imp_echo2_dt_ms
extern "C" int analyze_stereo_stats(const float* L, const float* R, int n, int sr, int is_impulse, double* out) {
    if (n <= 0 || sr < 8000) return -1;
    std::memset(out, 0, sizeof(double) * 11);

    int nonfinite = 0;
    double eL = 0.0, eR = 0.0, lr = 0.0, pkL = 0.0, pkR = 0.0;
    const int s0 = is_impulse ? 0 : std::min(n / 8, sr);
    const int s1 = is_impulse ? n : std::max(s0 + 1, n - std::min(n / 8, sr));
    for (int i = s0; i < s1; ++i) {
        const float l = L[i], r = R[i];
        if (!std::isfinite(l) || !std::isfinite(r)) { ++nonfinite; continue; }
        eL += static_cast<double>(l) * l;
        eR += static_cast<double>(r) * r;
        lr += static_cast<double>(l) * r;
        pkL = std::max(pkL, std::fabs(static_cast<double>(l)));
        pkR = std::max(pkR, std::fabs(static_cast<double>(r)));
    }
    const double cnt = std::max(1, s1 - s0);
    out[0] = 20.0 * std::log10(std::max(std::sqrt(eL / cnt), 1e-10));
    out[1] = 20.0 * std::log10(std::max(std::sqrt(eR / cnt), 1e-10));
    out[2] = 20.0 * std::log10(std::max(pkL, 1e-10));
    out[3] = 20.0 * std::log10(std::max(pkR, 1e-10));
    out[4] = (eL > 1e-24 && eR > 1e-24) ? (lr / std::sqrt(eL * eR)) : 0.0;
    out[5] = nonfinite;

    if (is_impulse) {
        const float* ch = (pkL >= pkR) ? L : R;
        int mxI = 0;
        float mxV = 0.0f;
        for (int i = 0; i < n; ++i) {
            if (std::fabs(ch[i]) > mxV) { mxV = std::fabs(ch[i]); mxI = i; }
        }
        out[6] = mxI * 1000.0 / sr;
        const int search_lo = mxI + std::max(4, static_cast<int>(0.0002 * sr));
        const int search_hi = std::min(n - 2, mxI + static_cast<int>(0.020 * sr));
        std::vector<int> peaks;
        const int rad = std::max(4, static_cast<int>(0.0004 * sr));
        for (int i = search_lo; i < search_hi; ++i) {
            const float a = std::fabs(ch[i]);
            if (a > mxV * 0.03f && a >= std::fabs(ch[i - 1]) && a >= std::fabs(ch[i + 1])) {
                bool dom = true;
                for (int k = std::max(search_lo, i - rad); k <= std::min(search_hi, i + rad); ++k) {
                    if (std::fabs(ch[k]) > a) { dom = false; break; }
                }
                if (dom) peaks.push_back(i);
            }
        }
        if (peaks.size() >= 1) {
            const int p1 = peaks[0];
            out[7] = (p1 - mxI) * 1000.0 / sr;
            out[8] = 20.0 * std::log10(std::fabs(ch[p1]) / std::max(mxV, 1e-10f));
            out[9] = (ch[p1] >= 0.0f) ? 1.0 : -1.0;
        }
        if (peaks.size() >= 2) {
            out[10] = (peaks[1] - mxI) * 1000.0 / sr;
        }
    }
    return 0;
}
"""


def load_native_lib() -> ctypes.CDLL:
    h = hashlib.sha256(CPP_SOURCE.encode("utf-8")).hexdigest()[:12]
    dylib = Path(f"/tmp/buzzrig_mod_lib_{h}.dylib")
    if not dylib.exists():
        src = Path(f"/tmp/buzzrig_mod_lib_{h}.cpp")
        src.write_text(CPP_SOURCE, encoding="utf-8")
        subprocess.run(
            ["clang++", "-O2", "-std=c++17", "-shared", "-fPIC", "-framework", "Accelerate",
             str(src), "-o", str(dylib)],
            check=True,
        )
    lib = ctypes.CDLL(str(dylib))
    f_ptr = ctypes.POINTER(ctypes.c_float)
    d_ptr = ctypes.POINTER(ctypes.c_double)
    lib.analyze_phaser.argtypes = [f_ptr, f_ptr, ctypes.c_int, ctypes.c_int,
                                   ctypes.c_int, ctypes.c_int, ctypes.c_int, d_ptr]
    lib.analyze_phaser.restype = ctypes.c_int
    lib.analyze_chorus_noise.argtypes = [f_ptr, f_ptr, ctypes.c_int, ctypes.c_int, d_ptr]
    lib.analyze_chorus_noise.restype = ctypes.c_int
    lib.analyze_chorus_tone.argtypes = [f_ptr, ctypes.c_int, ctypes.c_int, d_ptr]
    lib.analyze_chorus_tone.restype = ctypes.c_int
    lib.analyze_stereo_stats.argtypes = [f_ptr, f_ptr, ctypes.c_int, ctypes.c_int, ctypes.c_int, d_ptr]
    lib.analyze_stereo_stats.restype = ctypes.c_int
    return lib


def probe_sr(path: Path) -> int:
    out = subprocess.check_output(
        ["ffprobe", "-v", "error", "-select_streams", "a:0",
         "-show_entries", "stream=sample_rate", "-of", "json", str(path)]
    )
    info = json.loads(out)
    return int(info["streams"][0]["sample_rate"])


def decode_stereo_f32(path: Path) -> tuple[array.array, array.array, int]:
    sr = probe_sr(path)
    raw = subprocess.check_output(
        ["ffmpeg", "-v", "error", "-i", str(path),
         "-f", "f32le", "-acodec", "pcm_f32le", "-ac", "2", "-"]
    )
    inter = array.array("f")
    inter.frombytes(raw)
    left = inter[0::2]
    right = inter[1::2]
    return left, right, sr


def buf_ptr(arr: array.array) -> ctypes.POINTER(ctypes.c_float):
    return (ctypes.c_float * len(arr)).from_buffer(arr)


def phaser_window_params(sr: int, rate_hint: float) -> tuple[int, int, int]:
    scale = 1
    if sr >= 80000:
        scale = 2
    if rate_hint > 3.0:
        return (9 + (1 if scale == 2 else 0), 192 * scale, 1)
    if rate_hint > 0.5:
        return (10 + (1 if scale == 2 else 0), 240 * scale, 2)
    return (11 + (1 if scale == 2 else 0), 960 * scale, 4)


def run_phaser(lib: ctypes.CDLL, dry: array.array, wet: array.array, sr: int, rate_hint: float) -> dict:
    n = min(len(dry), len(wet))
    log2n, hop, welch = phaser_window_params(sr, rate_hint)
    out = (ctypes.c_double * 15)()
    frames = lib.analyze_phaser(buf_ptr(dry), buf_ptr(wet), n, sr, log2n, hop, welch, out)
    return {
        "frames": frames,
        "dry_lag_smp": int(out[0]),
        "avg_notches": out[1],
        "n1_min_hz": out[2],
        "n1_max_hz": out[3],
        "n1_depth_med_db": out[4],
        "n2_min_hz": out[5],
        "n2_max_hz": out[6],
        "n2_depth_med_db": out[7],
        "n2_n1_ratio_med": out[8],
        "inter_peak_med_db": out[9],
        "lfo_hz": out[10],
        "lfo_h2": out[11],
        "lfo_h3": out[12],
        "n1_depth_p05_db": out[13],
        "n2_depth_p05_db": out[14],
    }


def active_len(dry: array.array, sr: int, thr: float = 1e-4) -> int:
    """Samples up to the end of the excitation + 1 s (run_phaser stops 1 s before the end of what it is given).
    Without this the trailing silence of the recordings (baseline_S7_noise: 3 s, S7_noise: 2 s) enters the p01
    notch bounds (fixes/phaser-ref.md: reference N1/N2 min 60/240 Hz were an artefact, real 71/466 Hz).
    Same rule as regress.py PHSRBlock._active_len."""
    i = len(dry) - 1
    while i > 0 and abs(dry[i]) <= thr:
        i -= 1
    return min(len(dry), i + 1 + sr)


def run_chorus_noise(lib: ctypes.CDLL, dry: array.array, wet: array.array, sr: int) -> dict:
    n = min(len(dry), len(wet))
    out = (ctypes.c_double * 16)()
    n_good = lib.analyze_chorus_noise(buf_ptr(dry), buf_ptr(wet), n, sr, out)
    return {
        "good_frames": n_good,
        "dry_lag_smp": int(out[0]),
        "g_dry": out[1],
        "wet_dry_rms_ratio": out[2],
        "total_dry_rms_ratio": out[3],
        "g_wet_mean": out[4],
        "g2_over_gw_mean": out[5],
        "tau_min_ms": out[6],
        "tau_med_ms": out[7],
        "tau_max_ms": out[8],
        "base_delay_ms": out[9],
        "mod_depth_ms": out[10],
        "lfo_hz": out[11],
        "lfo_amp_ms": out[12],
        "lfo_h2": out[13],
        "lfo_h3": out[14],
        "lfo_phase_deg": math.degrees(out[15]),
    }


def run_chorus_tone(lib: ctypes.CDLL, sig: array.array, sr: int) -> dict:
    out = (ctypes.c_double * 8)()
    n_peaks = lib.analyze_chorus_tone(buf_ptr(sig), len(sig), sr, out)
    return {
        "sideband_peaks": n_peaks,
        "carrier_dbfs": out[0],
        "dom_sb_df_hz": out[1],
        "dom_sb_dbc": out[2],
        "sb2_df_hz": out[3],
        "sb2_dbc": out[4],
        "sb3_df_hz": out[5],
        "sb3_dbc": out[6],
        "total_sb_dbc": out[7],
    }


def run_stereo(lib: ctypes.CDLL, left: array.array, right: array.array, sr: int, is_impulse: bool) -> dict:
    n = min(len(left), len(right))
    out = (ctypes.c_double * 11)()
    lib.analyze_stereo_stats(buf_ptr(left), buf_ptr(right), n, sr, 1 if is_impulse else 0, out)
    d = {
        "rms_l_dbfs": out[0],
        "rms_r_dbfs": out[1],
        "peak_l_dbfs": out[2],
        "peak_r_dbfs": out[3],
        "corr_lr": out[4],
        "nonfinite": int(out[5]),
    }
    if is_impulse:
        d.update({
            "imp_dry_ms": out[6],
            "imp_echo1_dt_ms": out[7],
            "imp_echo1_db_rel": out[8],
            "imp_echo1_sign": int(out[9]),
            "imp_echo2_dt_ms": out[10],
        })
    return d


def load_settings_meta() -> dict[str, dict[int, tuple[str, str]]]:
    meta: dict[str, dict[int, tuple[str, str]]] = {}
    settings_path = RUN_DIR / "settings-all.csv"
    if not settings_path.exists():
        return meta
    with settings_path.open(encoding="utf-8") as f:
        r = csv.reader(f)
        header = next(r, None)
        for row in r:
            if len(row) < 5:
                continue
            case = row[0]
            try:
                idx = int(row[1])
            except ValueError:
                continue
            if idx in (25, 26, 27, 28, 29, 30, 31):
                meta.setdefault(case, {})[idx] = (row[3], row[4])
    return meta


def parse_rate_from_formatted(val: str, default: float = 0.5) -> float:
    parts = val.strip().split()
    try:
        return float(parts[0])
    except (ValueError, IndexError):
        return default


def fmt(v) -> str:
    if v is None or v == "":
        return ""
    if isinstance(v, float):
        if math.isnan(v) or math.isinf(v):
            return ""
        return f"{v:.4f}"
    return str(v)


def run_v2_sweep(lib: ctypes.CDLL) -> None:
    meta = load_settings_meta()
    dry_noise_l, _, sr_n = decode_stereo_f32(REF_DIR / "baseline_S7_noise.wav")

    columns = [
        "group", "case", "param_idx", "knob_norm", "display_val", "signal", "sr",
        "dry_lag_smp", "rms_l_dbfs", "rms_r_dbfs", "corr_lr",
        "avg_notches", "n1_min_hz", "n1_max_hz", "n1_depth_med_db",
        "n2_min_hz", "n2_max_hz", "n2_depth_med_db", "n2_n1_ratio_med", "inter_peak_med_db",
        "g_dry", "wet_dry_rms_ratio", "total_dry_rms_ratio", "g_wet_mean", "g2_over_gw_mean",
        "tau_min_ms", "tau_med_ms", "tau_max_ms", "base_delay_ms", "mod_depth_ms",
        "lfo_hz", "lfo_amp_ms", "lfo_h2", "lfo_h3",
        "carrier_dbfs", "dom_sb_df_hz", "dom_sb_dbc", "sb2_df_hz", "sb2_dbc", "total_sb_dbc",
        "imp_echo1_dt_ms", "imp_echo1_db_rel", "imp_echo1_sign", "imp_echo2_dt_ms",
    ]
    rows: list[dict] = []

    def add_row(base: dict, **extra):
        row = {c: "" for c in columns}
        row.update(base)
        row.update(extra)
        rows.append(row)

    # 1. Phaser S7_noise
    phaser_cases = [
        ("phaser_0", 26, "0"),
        ("phaser_0.25", 26, "0.25"),
        ("interp_phaser_rate_0.37", 26, "0.37"),
        ("phaser_0.5", 26, "0.5"),
        ("interp_phaser_rate_0.68", 26, "0.68"),
        ("phaser_0.75", 26, "0.75"),
        ("phaser_1", 26, "1"),
    ]
    for case, pidx, kn in phaser_cases:
        wav = REF_DIR / f"{case}.wav"
        if not wav.exists():
            continue
        l, r, sr = decode_stereo_f32(wav)
        disp = meta.get(case, {}).get(pidx, (kn, ""))[1]
        if not disp:
            # Estimate rate hint from knob norm for stage2 interp files
            disp_hint = {"0.37": 0.20, "0.68": 1.63}.get(kn, 0.5)
        else:
            disp_hint = parse_rate_from_formatted(disp, 0.5)
        n_act = min(len(l), active_len(dry_noise_l, sr))  # 20.12.2026: trim trailing silence (fixes/regress-coverage-2.md)
        ph = run_phaser(lib, dry_noise_l[:n_act], l[:n_act], sr, disp_hint)
        st = run_stereo(lib, l, r, sr, False)
        add_row({
            "group": "phaser_rate", "case": case, "param_idx": pidx,
            "knob_norm": kn, "display_val": disp, "signal": "S7_noise", "sr": sr,
            "rms_l_dbfs": st["rms_l_dbfs"], "rms_r_dbfs": st["rms_r_dbfs"], "corr_lr": st["corr_lr"],
        }, **{k: ph[k] for k in (
            "dry_lag_smp", "avg_notches", "n1_min_hz", "n1_max_hz", "n1_depth_med_db",
            "n2_min_hz", "n2_max_hz", "n2_depth_med_db", "n2_n1_ratio_med", "inter_peak_med_db",
            "lfo_hz", "lfo_h2", "lfo_h3",
        )})
        print(f"[phaser] {case:26s} disp={disp or '?':>8s} LFO={ph['lfo_hz']:.4f}Hz "
              f"N1=[{ph['n1_min_hz']:.0f}..{ph['n1_max_hz']:.0f}] N2=[{ph['n2_min_hz']:.0f}..{ph['n2_max_hz']:.0f}] "
              f"d2={ph['n2_depth_med_db']:.1f}dB ratio={ph['n2_n1_ratio_med']:.2f} H2={ph['lfo_h2']:.3f} H3={ph['lfo_h3']:.3f}",
              flush=True)

    # 2. Chorus S7_noise
    chorus_specs = [
        ("chorus_rate", 28, [
            ("chorus_28_0_S7_noise", "0"),
            ("chorus_28_0.25_S7_noise", "0.25"),
            ("interp_chorus28_S7_noise_0.37", "0.37"),
            ("chorus_28_0.5_S7_noise", "0.5"),
            ("interp_chorus28_S7_noise_0.68", "0.68"),
            ("chorus_28_0.75_S7_noise", "0.75"),
            ("chorus_28_1_S7_noise", "1"),
        ]),
        ("chorus_depth", 29, [
            ("chorus_29_0_S7_noise", "0"),
            ("chorus_29_0.25_S7_noise", "0.25"),
            ("interp_chorus29_S7_noise_0.37", "0.37"),
            ("chorus_28_0.5_S7_noise", "0.5"),
            ("interp_chorus29_S7_noise_0.68", "0.68"),
            ("chorus_29_0.75_S7_noise", "0.75"),
            ("chorus_29_1_S7_noise", "1"),
        ]),
        ("chorus_feedback", 30, [
            ("chorus_30_0_S7_noise", "0"),
            ("chorus_30_0.25_S7_noise", "0.25"),
            ("interp_chorus30_S7_noise_0.37", "0.37"),
            ("chorus_28_0.5_S7_noise", "0.5"),
            ("interp_chorus30_S7_noise_0.68", "0.68"),
            ("chorus_30_0.75_S7_noise", "0.75"),
            ("chorus_30_1_S7_noise", "1"),
        ]),
        ("chorus_mix", 31, [
            ("chorus_31_0_S7_noise", "0"),
            ("chorus_31_0.25_S7_noise", "0.25"),
            ("interp_chorus31_S7_noise_0.37", "0.37"),
            ("chorus_31_0.5_S7_noise", "0.5"),
            ("interp_chorus31_S7_noise_0.68", "0.68"),
            ("chorus_31_0.75_S7_noise", "0.75"),
            ("chorus_28_0.5_S7_noise", "1"),
        ]),
    ]
    for grp, pidx, items in chorus_specs:
        for case, kn in items:
            wav = REF_DIR / f"{case}.wav"
            if not wav.exists():
                continue
            l, r, sr = decode_stereo_f32(wav)
            disp = meta.get(case, {}).get(pidx, (kn, ""))[1]
            ch = run_chorus_noise(lib, dry_noise_l, l, sr)
            st = run_stereo(lib, l, r, sr, False)
            add_row({
                "group": f"{grp}_noise", "case": case, "param_idx": pidx,
                "knob_norm": kn, "display_val": disp, "signal": "S7_noise", "sr": sr,
                "rms_l_dbfs": st["rms_l_dbfs"], "rms_r_dbfs": st["rms_r_dbfs"], "corr_lr": st["corr_lr"],
            }, **{k: ch[k] for k in (
                "dry_lag_smp", "g_dry", "wet_dry_rms_ratio", "total_dry_rms_ratio",
                "g_wet_mean", "g2_over_gw_mean", "tau_min_ms", "tau_med_ms", "tau_max_ms",
                "base_delay_ms", "mod_depth_ms", "lfo_hz", "lfo_amp_ms", "lfo_h2", "lfo_h3",
            )})
            print(f"[{grp:15s}] {case:32s} kn={kn:>4s} gD={ch['g_dry']:+.3f} w/d={ch['wet_dry_rms_ratio']:.3f} "
                  f"tau={ch['base_delay_ms']:.3f}±{ch['mod_depth_ms']:.3f}ms LFO={ch['lfo_hz']:.4f}Hz "
                  f"g2/gW={ch['g2_over_gw_mean']:+.3f}", flush=True)

    # 3. Chorus S7_tone (997 Hz FM sidebands)
    tone_cases = [
        ("chorus_rate_tone", 28, "chorus_28_0_S7_tone", "0"),
        ("chorus_rate_tone", 28, "chorus_28_0.25_S7_tone", "0.25"),
        ("chorus_rate_tone", 28, "interp_chorus28_S7_tone_0.37", "0.37"),
        ("chorus_rate_tone", 28, "chorus_28_0.5_S7_tone", "0.5"),
        ("chorus_rate_tone", 28, "interp_chorus28_S7_tone_0.68", "0.68"),
        ("chorus_rate_tone", 28, "chorus_28_0.75_S7_tone", "0.75"),
        ("chorus_rate_tone", 28, "chorus_28_1_S7_tone", "1"),
        ("chorus_depth_tone", 29, "chorus_29_0_S7_tone", "0"),
        ("chorus_depth_tone", 29, "chorus_29_0.25_S7_tone", "0.25"),
        ("chorus_depth_tone", 29, "interp_chorus29_S7_tone_0.37", "0.37"),
        ("chorus_depth_tone", 29, "interp_chorus29_S7_tone_0.68", "0.68"),
        ("chorus_depth_tone", 29, "chorus_29_0.75_S7_tone", "0.75"),
        ("chorus_depth_tone", 29, "chorus_29_1_S7_tone", "1"),
        ("chorus_feedback_tone", 30, "chorus_30_0_S7_tone", "0"),
        ("chorus_feedback_tone", 30, "chorus_30_0.25_S7_tone", "0.25"),
        ("chorus_feedback_tone", 30, "interp_chorus30_S7_tone_0.37", "0.37"),
        ("chorus_feedback_tone", 30, "interp_chorus30_S7_tone_0.68", "0.68"),
        ("chorus_feedback_tone", 30, "chorus_30_0.75_S7_tone", "0.75"),
        ("chorus_feedback_tone", 30, "chorus_30_1_S7_tone", "1"),
        ("chorus_mix_tone", 31, "chorus_31_0_S7_tone", "0"),
        ("chorus_mix_tone", 31, "chorus_31_0.25_S7_tone", "0.25"),
        ("chorus_mix_tone", 31, "interp_chorus31_S7_tone_0.37", "0.37"),
        ("chorus_mix_tone", 31, "chorus_31_0.5_S7_tone", "0.5"),
        ("chorus_mix_tone", 31, "interp_chorus31_S7_tone_0.68", "0.68"),
        ("chorus_mix_tone", 31, "chorus_31_0.75_S7_tone", "0.75"),
    ]
    for grp, pidx, case, kn in tone_cases:
        wav = REF_DIR / f"{case}.wav"
        if not wav.exists():
            continue
        l, r, sr = decode_stereo_f32(wav)
        disp = meta.get(case, {}).get(pidx, (kn, ""))[1]
        tn = run_chorus_tone(lib, l, sr)
        st = run_stereo(lib, l, r, sr, False)
        add_row({
            "group": grp, "case": case, "param_idx": pidx,
            "knob_norm": kn, "display_val": disp, "signal": "S7_tone", "sr": sr,
            "rms_l_dbfs": st["rms_l_dbfs"], "rms_r_dbfs": st["rms_r_dbfs"], "corr_lr": st["corr_lr"],
        }, **{k: tn[k] for k in (
            "carrier_dbfs", "dom_sb_df_hz", "dom_sb_dbc", "sb2_df_hz", "sb2_dbc", "total_sb_dbc",
        )})
        print(f"[{grp:20s}] {case:32s} car={tn['carrier_dbfs']:.2f}dB df={tn['dom_sb_df_hz']:+.3f}Hz ({tn['dom_sb_dbc']:.1f}dBc) totSB={tn['total_sb_dbc']:.1f}dBc", flush=True)

    # 4. Stereo phaser/chorus noise & impulse checks
    stereo_cases = [
        ("stereo_phaser", "stereo_phaser_L_noise", "S7s_L", False),
        ("stereo_phaser", "stereo_phaser_R_noise", "S7s_R", False),
        ("stereo_phaser", "stereo_phaser_LR_noise", "S7s_LR", False),
        ("stereo_phaser", "stereo_phaser_anti_noise", "S7s_anti", False),
        ("stereo_phaser", "stereo_phaser_indep_noise", "S7s_indep", False),
        ("stereo_chorus", "stereo_chorus_L_noise", "S7s_L", False),
        ("stereo_chorus", "stereo_chorus_R_noise", "S7s_R", False),
        ("stereo_chorus", "stereo_chorus_LR_noise", "S7s_LR", False),
        ("stereo_chorus", "stereo_chorus_anti_noise", "S7s_anti", False),
        ("stereo_chorus", "stereo_chorus_indep_noise", "S7s_indep", False),
        ("stereo_chorus_imp", "stereo_chorus_L", "S1_L", True),
        ("stereo_chorus_imp", "stereo_chorus_R", "S1_R", True),
        ("stereo_chorus_imp", "stereo_chorus_LR", "S1_LR", True),
        ("stereo_chorus_imp", "stereo_chorus_anti", "S1_anti", True),
    ]
    for grp, case, sig_name, is_imp in stereo_cases:
        wav = REF_DIR / f"{case}.wav"
        if not wav.exists():
            continue
        l, r, sr = decode_stereo_f32(wav)
        st = run_stereo(lib, l, r, sr, is_imp)
        extra = {}
        if is_imp:
            extra = {k: st[k] for k in ("imp_echo1_dt_ms", "imp_echo1_db_rel", "imp_echo1_sign", "imp_echo2_dt_ms")}
        add_row({
            "group": grp, "case": case, "param_idx": "", "knob_norm": "", "display_val": "",
            "signal": sig_name, "sr": sr,
            "rms_l_dbfs": st["rms_l_dbfs"], "rms_r_dbfs": st["rms_r_dbfs"], "corr_lr": st["corr_lr"],
        }, **extra)
        print(f"[{grp:17s}] {case:28s} L={st['rms_l_dbfs']:+6.2f}dB R={st['rms_r_dbfs']:+6.2f}dB corr={st['corr_lr']:+.4f}"
              + (f" e1={st['imp_echo1_dt_ms']:.3f}ms({st['imp_echo1_db_rel']:.1f}dB,s={st['imp_echo1_sign']:+d})" if is_imp else ""),
              flush=True)

    # 5. DI reference cases (phaser_mid_A03/A06, chorus_mid_A03/A06)
    for case, sig_name in [
        ("phaser_mid_A03", "A03"),
        ("phaser_mid_A06", "A06"),
        ("chorus_mid_A03", "A03"),
        ("chorus_mid_A06", "A06"),
    ]:
        wav = REF_DIR / f"{case}.wav"
        if not wav.exists():
            continue
        l, r, sr = decode_stereo_f32(wav)
        st = run_stereo(lib, l, r, sr, False)
        add_row({
            "group": "di_reference", "case": case, "param_idx": "", "knob_norm": "0.5", "display_val": "",
            "signal": sig_name, "sr": sr,
            "rms_l_dbfs": st["rms_l_dbfs"], "rms_r_dbfs": st["rms_r_dbfs"], "corr_lr": st["corr_lr"],
        })
        print(f"[di_reference     ] {case:28s} L={st['rms_l_dbfs']:+6.2f}dB R={st['rms_r_dbfs']:+6.2f}dB corr={st['corr_lr']:+.4f}",
              flush=True)

    METRICS_DIR.mkdir(parents=True, exist_ok=True)
    with OUT_CSV.open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=columns)
        w.writeheader()
        for row in rows:
            w.writerow({k: fmt(v) for k, v in row.items()})
    print(f"\nWrote {len(rows)} rows to {OUT_CSV}")


def main() -> int:
    ap = argparse.ArgumentParser(description="Analyze Phaser & Chorus modulation WAVs")
    ap.add_argument("--analyze-file", type=Path, help="Analyze a single WAV file and print JSON")
    ap.add_argument("--effect", choices=["phaser", "chorus_noise", "chorus_tone", "stereo"], default="phaser")
    ap.add_argument("--dry", type=Path, help="Dry reference WAV for phaser/chorus_noise")
    ap.add_argument("--channel", choices=["L", "R"], default="L")
    ap.add_argument("--rate-hint", type=float, default=0.5)
    ap.add_argument("--fast", action="store_true", help="Hint fast LFO windowing for phaser")
    ap.add_argument("--impulse", action="store_true", help="Treat input as impulse for stereo stats")
    args = ap.parse_args()

    lib = load_native_lib()
    if args.analyze_file is None:
        run_v2_sweep(lib)
        return 0

    l, r, sr = decode_stereo_f32(args.analyze_file)
    ch = l if args.channel == "L" else r
    result: dict = {"file": str(args.analyze_file), "sr": sr, "channel": args.channel, "effect": args.effect}
    st = run_stereo(lib, l, r, sr, args.impulse)
    result["stereo"] = st

    if args.effect == "phaser":
        if not args.dry:
            ap.error("--dry is required for --effect phaser")
        dl, _, _ = decode_stereo_f32(args.dry)
        hint = max(args.rate_hint, 5.0 if args.fast else 0.0)
        result["metrics"] = run_phaser(lib, dl, ch, sr, hint)
    elif args.effect == "chorus_noise":
        if not args.dry:
            ap.error("--dry is required for --effect chorus_noise")
        dl, _, _ = decode_stereo_f32(args.dry)
        result["metrics"] = run_chorus_noise(lib, dl, ch, sr)
    elif args.effect == "chorus_tone":
        result["metrics"] = run_chorus_tone(lib, ch, sr)
    elif args.effect == "stereo":
        result["metrics"] = st

    print(json.dumps(result, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
