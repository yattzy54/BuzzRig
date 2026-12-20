# Регрессия Reverb — rev-baseline

Запуск 20261220-114020, backend `plugin`, бинарник `build-reverb/buzzrig_render` (SHA-256 `dce590d85d04a83a…`).
Кейсов: 14 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | rev_dark_hf_delta_db | -4.29 | -8.99 | -4.70 | ≤-2 | pass |
| plugin | rev_dark_rt60_8k_ratio | 1.86 | 1.52 | 0.81 | ≤0.85 | pass |
| plugin | rev_mix_wet_rel_db | -100.00 | -100.00 | 0.00 | |Δ|≤0.5 | pass |
| plugin | rev_mix_wet_rel_db | -9.54 | -9.54 | -0.00 | |Δ|≤0.5 | pass |
| plugin | rev_mix_wet_rel_db | -3.52 | -3.52 | 0.00 | |Δ|≤0.5 | pass |
| plugin | rev_mix_wet_rel_db | 0.00 | 0.00 | 0.00 | |Δ|≤0.5 | pass |
| plugin | failed_points | 0.00 | 0.00 | 0.00 | 0 из 24 | pass |

## Кейсы Reverb

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| stereo_reverb0_anti | LR | mono_anti_silence_db | -300.00 | -300.00 | 0.00 | ≤-120 | pass |
| stereo_reverb1_anti | LR | mono_anti_silence_db | -300.00 | -300.00 | 0.00 | ≤-120 | pass |
| rev_predelay_44100 | 44100Hz | predelay_ms | 51.02 | 51.27 | 0.25 | |Δ|≤1.5 | pass |
| rev_predelay_48000 | 48000Hz | predelay_ms | 51.02 | 51.27 | 0.25 | |Δ|≤1.5 | pass |
| rev_predelay_96000 | 96000Hz | predelay_ms | 51.02 | 51.27 | 0.25 | |Δ|≤1.5 | pass |
| reverb_0_0.5 | BB | rt60_pct | 4.73 | 4.90 | 3.65 | |Δ%|≤15 | pass |
| reverb_0_0.5 | 125Hz | rt60_octave_pct | 5.00 | 5.64 | 12.75 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 250Hz | rt60_octave_pct | 5.12 | 5.68 | 10.92 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 500Hz | rt60_octave_pct | 5.11 | 5.58 | 9.30 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 1000Hz | rt60_octave_pct | 4.95 | 5.36 | 8.21 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 2000Hz | rt60_octave_pct | 4.55 | 4.92 | 8.29 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 4000Hz | rt60_octave_pct | 3.96 | 4.09 | 3.27 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 8000Hz | rt60_octave_pct | 3.31 | 3.02 | -8.59 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 100-1000ms | window_energy_pct | 93.90 | 94.82 | 0.98 | |Δ%|≤15 | pass |
| reverb_0_0.5 | total | tail_level_delta_db | 0.00 | 0.10 | 0.10 | |Δ|≤ (info) |  |
| reverb_0_0.5 | mix 100% | rev_mix_dry_db | -100.00 | -100.00 | 0.00 | |Δ|≤0.5 | pass |
| reverb_0_1 | BB | rt60_pct | 8.81 | 9.17 | 4.04 | |Δ%|≤15 | pass |
| reverb_0_1 | 125Hz | rt60_octave_pct | 8.94 | 9.93 | 11.05 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 250Hz | rt60_octave_pct | 9.52 | 10.43 | 9.52 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 500Hz | rt60_octave_pct | 9.71 | 10.37 | 6.90 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 1000Hz | rt60_octave_pct | 9.16 | 9.87 | 7.72 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 2000Hz | rt60_octave_pct | 8.04 | 8.73 | 8.48 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 4000Hz | rt60_octave_pct | 6.66 | 6.98 | 4.91 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 8000Hz | rt60_octave_pct | 5.22 | 4.72 | -9.61 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 100-1000ms | window_energy_pct | 79.80 | 83.71 | 4.91 | |Δ%|≤15 | pass |
| reverb_0_1 | total | tail_level_delta_db | 0.00 | -0.29 | -0.29 | |Δ|≤ (info) |  |
| reverb_1_0.5 | BB | rt60_pct | 13.91 | 13.18 | -5.22 | |Δ%|≤15 | pass |
| reverb_1_0.5 | 125Hz | rt60_octave_pct | 13.19 | 12.76 | -3.25 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 250Hz | rt60_octave_pct | 14.36 | 14.62 | 1.83 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 500Hz | rt60_octave_pct | 15.03 | 15.18 | 1.01 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 1000Hz | rt60_octave_pct | 15.03 | 14.11 | -6.08 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 2000Hz | rt60_octave_pct | 14.27 | 12.53 | -12.14 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 4000Hz | rt60_octave_pct | 11.91 | 10.35 | -13.11 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 8000Hz | rt60_octave_pct | 7.58 | 7.83 | 3.27 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 100-1000ms | window_energy_pct | 80.12 | 75.45 | -5.83 | |Δ%|≤15 | pass |
| reverb_1_0.5 | total | tail_level_delta_db | 0.00 | -0.26 | -0.26 | |Δ|≤ (info) |  |
| reverb_1_1 | BB | rt60_pct | 25.97 | 26.26 | 1.15 | |Δ%|≤15 | pass |
| reverb_1_1 | 125Hz | rt60_octave_pct | 22.60 | 21.60 | -4.44 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 250Hz | rt60_octave_pct | 24.82 | 25.23 | 1.65 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 500Hz | rt60_octave_pct | 26.34 | 27.67 | 5.03 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 1000Hz | rt60_octave_pct | 26.65 | 28.00 | 5.03 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 2000Hz | rt60_octave_pct | 26.24 | 25.76 | -1.84 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 4000Hz | rt60_octave_pct | 23.86 | 21.73 | -8.93 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 8000Hz | rt60_octave_pct | 16.00 | 15.40 | -3.73 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 100-1000ms | window_energy_pct | 64.92 | 57.62 | -11.24 | |Δ%|≤15 | pass |
| reverb_1_1 | total | tail_level_delta_db | 0.00 | 0.11 | 0.11 | |Δ|≤ (info) |  |
| reverb_133_0 | mix 0% | rev_mix_dry_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.5 | pass |
| reverb_133_0.25 | mix 25% | rev_mix_dry_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.5 | pass |
| reverb_133_0.5 | mix 50% | rev_mix_dry_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.5 | pass |
| reverb_133_0.75 | mix 75% | rev_mix_dry_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.5 | pass |

## Непройденные точки (0)

Нет.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
