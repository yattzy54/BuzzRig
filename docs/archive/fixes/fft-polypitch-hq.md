# FFT Alignment & PolyPitchEngine HQ Formant Fix

## 1. RealFFT 64-byte Alignment (`src/dsp/RealFFT.h`)
- Replaced `std::vector<float> splitReal_, splitImag_` with an internal RAII `AlignedFloatBuffer` backed by `posix_memalign(..., 64, padded)` and `std::free()` in `reset()`/`resize()`/destructor.
- Zero-initializes allocated memory via `std::memset`.

### Determinism Verification (20/20 runs)
- Binary: `$S/bin/pitch_cli_dev`
- Command: `pitch_cli_dev docs/gojira-measurements/probe.wav out_i.wav -5 ultra 65 100 0` (`i = 1..20`)
- Result: **20/20 identical SHA-256** (`UNIQUE_HASHES=1`):
  `53f33d4bf07ff93cc7f7c731bfbf67a06e5279a3cc924bd2dcd2ca89ba582d66`

## 2. PolyPitchEngine HQ Formant Correction (`src/dsp/PolyPitchEngine.h`, `src/dsp/PolyPitchEngine.cpp`)
- **`estimateSpectralEnvelope()`**: Only marks Bark bands with `maxMag > max(1e-6, maxFrameMag * 1e-3)` (-60 dB relative to frame peak) as active. Empty/inactive bands on sparse harmonic spectra are linearly interpolated between neighboring active bands (and clamp-extrapolated at edges) instead of collapsing into the `-120 dB` noise floor. Silent frames leave the envelope unchanged.
- **`synthesizeShiftedSpectrum()`**: Replaced the hard `±12 dB` clamp on `logDiff` with a soft `tanh` limiter capped at `±6 dB` (`kMaxLogDiff = 0.693147f`).
- **Time-smoothed per-frame energy normalization**: Added `prevFormantEnergyScale_` (15 ms EMA, clamped to `[0.5, 2.0]`) comparing total output vs input spectral energy when `formantAmt > 1e-4`.

## 3. Build
```bash
clang++ -std=c++20 -O2 -framework Accelerate -Isrc tests/pitch_cli.cpp src/dsp/PolyPitchEngine.cpp -o "$S/bin/pitch_cli_dev"
```
Compiled cleanly with exit code 0.

## 4. Verification Metrics
### Sine Sweep 82–3520 Hz (`-5 st`)
| Mode | Formant | Median `\|ΔRMS\|` | Max `\|ΔRMS\|` | Target |
|------|---------|-------------------|----------------|--------|
| tight | 0 | 0.002 dB | 0.695 dB | — |
| tight | 65 | 0.159 dB | 0.519 dB | ≤ 0.5 dB (PASS) |
| tight | 100 | 0.120 dB | 0.521 dB | ≤ 0.5 dB (PASS) |
| ultra | 0 | 0.015 dB | 0.168 dB | — |
| ultra | 65 | 0.226 dB | 0.433 dB | ≤ 0.5 dB (PASS) |
| ultra | 100 | 0.146 dB | 0.648 dB | ≤ 0.5 dB (PASS) |

### Worst Controls Baseline (`v2/runs/2026-12-19-v2/metrics/transpose-worst-controls.csv`)
Top worst rows in the baseline CSV were low-frequency `tr_+11` `tight` `formant=0`:
- `41.2 Hz`: `-2.15 dB`
- `55.0 Hz`: `-0.85 dB`
- `61.74 Hz`: `-0.71 dB`
- `73.42 Hz`: `-0.52 dB`
- `82.41 Hz`: `-0.41 dB`
