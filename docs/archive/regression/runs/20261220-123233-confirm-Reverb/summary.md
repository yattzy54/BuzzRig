# Регрессия Reverb — confirm-Reverb

Запуск 20261220-123233, backend `plugin`, бинарник `build/buzzrig_render` (SHA-256 `eb7e31a46393a4a3…`).
Кейсов: 24 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | rev_rate_rt60_8k_pct | 3.23 | 3.20 | -1.06 | |Δ%|≤10 | pass |
| plugin | rev_rate_rt60_8k_pct | 3.23 | 3.26 | 0.78 | |Δ%|≤10 | pass |
| plugin | rev_dark_hf_delta_db | -3.06 | -8.49 | -5.42 | ≤-2 | pass |
| plugin | rev_dark_rt60_8k_ratio | 2.29 | 1.54 | 0.67 | ≤0.85 | pass |
| plugin | rev_mix_wet_rel_db | -100.00 | -100.00 | 0.00 | |Δ|≤0.5 | pass |
| plugin | rev_mix_wet_rel_db | -9.54 | -9.54 | -0.00 | |Δ|≤0.5 | pass |
| plugin | rev_mix_wet_rel_db | -3.52 | -3.52 | 0.00 | |Δ|≤0.5 | pass |
| plugin | rev_mix_wet_rel_db | 0.00 | 0.00 | 0.00 | |Δ|≤0.5 | pass |
| plugin | rev_mix_wet_rel_db | 0.00 | -2.55 | -2.55 | |Δ|≤0.5 | FAIL |
| plugin | rev_mix_wet_rel_db | 0.00 | -2.55 | -2.55 | |Δ|≤0.5 | FAIL |
| plugin | rev_mix_wet_rel_db | 0.00 | -2.55 | -2.55 | |Δ|≤0.5 | FAIL |
| plugin | rev_mix_wet_rel_db | 0.00 | -2.55 | -2.55 | |Δ|≤0.5 | FAIL |
| plugin | failed_points | 0.00 | 4.00 | 4.00 | 0 из 40 | FAIL |

## Кейсы Reverb

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| stereo_reverb0_anti | LR | mono_anti_silence_db | -300.00 | -300.00 | 0.00 | ≤-120 | pass |
| stereo_reverb1_anti | LR | mono_anti_silence_db | -300.00 | -300.00 | 0.00 | ≤-120 | pass |
| rev_predelay_44100 | 44100Hz | predelay_ms | 51.02 | 51.22 | 0.20 | |Δ|≤1.5 | pass |
| rev_predelay_48000 | 48000Hz | predelay_ms | 51.02 | 51.23 | 0.21 | |Δ|≤1.5 | pass |
| rev_predelay_96000 | 96000Hz | predelay_ms | 51.02 | 51.25 | 0.23 | |Δ|≤1.5 | pass |
| reverb_0_0.5 | BB | rt60_pct | 4.73 | 4.46 | -5.57 | |Δ%|≤15 | pass |
| reverb_0_0.5 | 125Hz | rt60_octave_pct | 5.00 | 5.12 | 2.27 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 250Hz | rt60_octave_pct | 5.12 | 5.25 | 2.53 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 500Hz | rt60_octave_pct | 5.11 | 5.16 | 1.06 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 1000Hz | rt60_octave_pct | 4.95 | 4.99 | 0.79 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 2000Hz | rt60_octave_pct | 4.55 | 4.71 | 3.60 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 4000Hz | rt60_octave_pct | 3.96 | 4.07 | 2.81 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 8000Hz | rt60_octave_pct | 3.31 | 3.12 | -5.64 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 100-1000ms | window_energy_pct | 93.90 | 95.99 | 2.23 | |Δ%|≤15 | pass |
| reverb_0_0.5 | total | tail_level_delta_db | 0.00 | 0.46 | 0.46 | |Δ|≤ (info) |  |
| reverb_0_0.5 | mix 100% | rev_mix_dry_db | -100.00 | -100.00 | 0.00 | |Δ|≤0.5 | pass |
| reverb_0_1 | BB | rt60_pct | 8.81 | 8.37 | -5.03 | |Δ%|≤15 | pass |
| reverb_0_1 | 125Hz | rt60_octave_pct | 8.94 | 8.99 | 0.55 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 250Hz | rt60_octave_pct | 9.52 | 9.42 | -1.08 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 500Hz | rt60_octave_pct | 9.71 | 9.67 | -0.41 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 1000Hz | rt60_octave_pct | 9.16 | 9.35 | 2.03 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 2000Hz | rt60_octave_pct | 8.04 | 8.43 | 4.81 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 4000Hz | rt60_octave_pct | 6.66 | 6.91 | 3.85 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 8000Hz | rt60_octave_pct | 5.22 | 5.01 | -4.09 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 100-1000ms | window_energy_pct | 79.80 | 86.15 | 7.97 | |Δ%|≤15 | pass |
| reverb_0_1 | total | tail_level_delta_db | 0.00 | 0.01 | 0.01 | |Δ|≤ (info) |  |
| reverb_1_0.5 | BB | rt60_pct | 13.91 | 13.21 | -4.98 | |Δ%|≤15 | pass |
| reverb_1_0.5 | 125Hz | rt60_octave_pct | 13.19 | 12.47 | -5.47 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 250Hz | rt60_octave_pct | 14.36 | 13.45 | -6.31 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 500Hz | rt60_octave_pct | 15.03 | 14.42 | -4.07 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 1000Hz | rt60_octave_pct | 15.03 | 14.18 | -5.61 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 2000Hz | rt60_octave_pct | 14.27 | 13.32 | -6.67 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 4000Hz | rt60_octave_pct | 11.91 | 11.33 | -4.86 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 8000Hz | rt60_octave_pct | 7.58 | 8.02 | 5.77 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 100-1000ms | window_energy_pct | 80.12 | 76.54 | -4.46 | |Δ%|≤15 | pass |
| reverb_1_0.5 | total | tail_level_delta_db | 0.00 | -0.03 | -0.03 | |Δ|≤ (info) |  |
| reverb_1_1 | BB | rt60_pct | 25.97 | 23.92 | -7.89 | |Δ%|≤15 | pass |
| reverb_1_1 | 125Hz | rt60_octave_pct | 22.60 | 21.33 | -5.64 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 250Hz | rt60_octave_pct | 24.82 | 23.65 | -4.74 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 500Hz | rt60_octave_pct | 26.34 | 25.25 | -4.15 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 1000Hz | rt60_octave_pct | 26.65 | 25.54 | -4.19 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 2000Hz | rt60_octave_pct | 26.24 | 23.84 | -9.13 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 4000Hz | rt60_octave_pct | 23.86 | 21.08 | -11.63 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 8000Hz | rt60_octave_pct | 16.00 | 16.26 | 1.61 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 100-1000ms | window_energy_pct | 64.92 | 58.74 | -9.53 | |Δ%|≤15 | pass |
| reverb_1_1 | total | tail_level_delta_db | 0.00 | 0.74 | 0.74 | |Δ|≤ (info) |  |
| reverb_133_0 | mix 0% | rev_mix_dry_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.5 | pass |
| reverb_133_0.25 | mix 25% | rev_mix_dry_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.5 | pass |
| reverb_133_0.5 | mix 50% | rev_mix_dry_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.5 | pass |
| reverb_133_0.75 | mix 75% | rev_mix_dry_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.5 | pass |
| shimmer_mid_A01 | wet/in | rev_shimmer_gtr_wet_db | -12.78 | -12.58 | 0.20 | |Δ|≤2 | pass |
| shimmer_mid_A02 | wet/in | rev_shimmer_gtr_wet_db | -12.92 | -12.92 | -0.00 | |Δ|≤2 | pass |
| shimmer_mid_A03 | wet/in | rev_shimmer_gtr_wet_db | -13.78 | -12.82 | 0.96 | |Δ|≤2 | pass |
| shimmer_mid_A04 | wet/in | rev_shimmer_gtr_wet_db | -13.02 | -12.66 | 0.35 | |Δ|≤2 | pass |
| shimmer_mid_A05 | wet/in | rev_shimmer_gtr_wet_db | -11.72 | -12.08 | -0.36 | |Δ|≤2 | pass |
| shimmer_mid_A06 | wet/in | rev_shimmer_gtr_wet_db | -13.17 | -12.01 | 1.16 | |Δ|≤2 | pass |
| reverb_133_0.8 | mix 80% | rev_mix_dry_db | -1.88 | -1.94 | -0.06 | |Δ|≤0.5 | pass |
| reverb_133_0.85 | mix 85% | rev_mix_dry_db | -4.38 | -4.44 | -0.06 | |Δ|≤0.5 | pass |
| reverb_133_0.9 | mix 90% | rev_mix_dry_db | -7.90 | -7.96 | -0.06 | |Δ|≤0.5 | pass |
| reverb_133_0.95 | mix 95% | rev_mix_dry_db | -13.92 | -13.98 | -0.06 | |Δ|≤0.5 | pass |

## Непройденные точки (0)

Нет.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
