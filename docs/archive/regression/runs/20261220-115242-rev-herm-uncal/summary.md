# Регрессия Reverb — rev-herm-uncal

Запуск 20261220-115242, backend `plugin`, бинарник `build-reverb/buzzrig_render` (SHA-256 `0c624cba39e8b477…`).
Кейсов: 14 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | rev_dark_hf_delta_db | -2.34 | -8.04 | -5.70 | ≤-2 | pass |
| plugin | rev_dark_rt60_8k_ratio | 3.68 | 2.52 | 0.68 | ≤0.85 | pass |
| plugin | rev_mix_wet_rel_db | -100.00 | -100.00 | 0.00 | |Δ|≤0.5 | pass |
| plugin | rev_mix_wet_rel_db | -9.54 | -9.54 | -0.00 | |Δ|≤0.5 | pass |
| plugin | rev_mix_wet_rel_db | -3.52 | -3.52 | 0.00 | |Δ|≤0.5 | pass |
| plugin | rev_mix_wet_rel_db | 0.00 | 0.00 | 0.00 | |Δ|≤0.5 | pass |
| plugin | failed_points | 0.00 | 1.00 | 1.00 | 0 из 24 | FAIL |

## Кейсы Reverb

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| stereo_reverb0_anti | LR | mono_anti_silence_db | -300.00 | -300.00 | 0.00 | ≤-120 | pass |
| stereo_reverb1_anti | LR | mono_anti_silence_db | -300.00 | -300.00 | 0.00 | ≤-120 | pass |
| rev_predelay_44100 | 44100Hz | predelay_ms | 51.02 | 51.27 | 0.25 | |Δ|≤1.5 | pass |
| rev_predelay_48000 | 48000Hz | predelay_ms | 51.02 | 51.25 | 0.23 | |Δ|≤1.5 | pass |
| rev_predelay_96000 | 96000Hz | predelay_ms | 51.02 | 51.27 | 0.25 | |Δ|≤1.5 | pass |
| reverb_0_0.5 | BB | rt60_pct | 4.73 | 5.09 | 7.68 | |Δ%|≤15 | pass |
| reverb_0_0.5 | 125Hz | rt60_octave_pct | 5.00 | 5.65 | 12.92 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 250Hz | rt60_octave_pct | 5.12 | 5.71 | 11.45 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 500Hz | rt60_octave_pct | 5.11 | 5.67 | 11.03 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 1000Hz | rt60_octave_pct | 4.95 | 5.62 | 13.54 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 2000Hz | rt60_octave_pct | 4.55 | 5.51 | 21.08 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 4000Hz | rt60_octave_pct | 3.96 | 5.07 | 28.14 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 8000Hz | rt60_octave_pct | 3.31 | 4.26 | 28.83 | |Δ%|≤15 (info) |  |
| reverb_0_0.5 | 100-1000ms | window_energy_pct | 93.90 | 93.21 | -0.73 | |Δ%|≤15 | pass |
| reverb_0_0.5 | total | tail_level_delta_db | 0.00 | 2.05 | 2.05 | |Δ|≤ (info) |  |
| reverb_0_0.5 | mix 100% | rev_mix_dry_db | -100.00 | -100.00 | 0.00 | |Δ|≤0.5 | pass |
| reverb_0_1 | BB | rt60_pct | 8.81 | 9.57 | 8.60 | |Δ%|≤15 | pass |
| reverb_0_1 | 125Hz | rt60_octave_pct | 8.94 | 9.96 | 11.44 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 250Hz | rt60_octave_pct | 9.52 | 10.53 | 10.57 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 500Hz | rt60_octave_pct | 9.71 | 10.65 | 9.78 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 1000Hz | rt60_octave_pct | 9.16 | 10.58 | 15.49 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 2000Hz | rt60_octave_pct | 8.04 | 10.11 | 25.66 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 4000Hz | rt60_octave_pct | 6.66 | 9.09 | 36.57 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 8000Hz | rt60_octave_pct | 5.22 | 7.37 | 41.10 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 100-1000ms | window_energy_pct | 79.80 | 79.67 | -0.16 | |Δ%|≤15 | pass |
| reverb_0_1 | total | tail_level_delta_db | 0.00 | 1.94 | 1.94 | |Δ|≤ (info) |  |
| reverb_1_0.5 | BB | rt60_pct | 13.91 | 13.49 | -3.02 | |Δ%|≤15 | pass |
| reverb_1_0.5 | 125Hz | rt60_octave_pct | 13.19 | 12.83 | -2.76 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 250Hz | rt60_octave_pct | 14.36 | 14.77 | 2.86 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 500Hz | rt60_octave_pct | 15.03 | 15.44 | 2.69 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 1000Hz | rt60_octave_pct | 15.03 | 14.81 | -1.46 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 2000Hz | rt60_octave_pct | 14.27 | 13.87 | -2.81 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 4000Hz | rt60_octave_pct | 11.91 | 12.56 | 5.44 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 8000Hz | rt60_octave_pct | 7.58 | 10.82 | 42.70 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 100-1000ms | window_energy_pct | 80.12 | 70.90 | -11.51 | |Δ%|≤15 | pass |
| reverb_1_0.5 | total | tail_level_delta_db | 0.00 | 1.98 | 1.98 | |Δ|≤ (info) |  |
| reverb_1_1 | BB | rt60_pct | 25.97 | 27.24 | 4.92 | |Δ%|≤15 | pass |
| reverb_1_1 | 125Hz | rt60_octave_pct | 22.60 | 21.96 | -2.82 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 250Hz | rt60_octave_pct | 24.82 | 25.92 | 4.42 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 500Hz | rt60_octave_pct | 26.34 | 28.89 | 9.67 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 1000Hz | rt60_octave_pct | 26.65 | 29.56 | 10.90 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 2000Hz | rt60_octave_pct | 26.24 | 28.02 | 6.78 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 4000Hz | rt60_octave_pct | 23.86 | 25.43 | 6.60 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 8000Hz | rt60_octave_pct | 16.00 | 22.13 | 38.30 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 100-1000ms | window_energy_pct | 64.92 | 51.51 | -20.66 | |Δ%|≤15 | FAIL |
| reverb_1_1 | total | tail_level_delta_db | 0.00 | 2.65 | 2.65 | |Δ|≤ (info) |  |
| reverb_133_0 | mix 0% | rev_mix_dry_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.5 | pass |
| reverb_133_0.25 | mix 25% | rev_mix_dry_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.5 | pass |
| reverb_133_0.5 | mix 50% | rev_mix_dry_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.5 | pass |
| reverb_133_0.75 | mix 75% | rev_mix_dry_db | 0.06 | 0.00 | -0.06 | |Δ|≤0.5 | pass |

## Непройденные точки (1)

| Кейс | Режим | Formant | Точка | Метрика | Эталон | Кандидат | Δ | Допуск |
|---|---|---:|---|---|---:|---:|---:|---|
| reverb_1_1 | plugin |  | 100-1000ms | window_energy_pct | 64.92 | 51.51 | -20.66 | |Δ%|≤15 |

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
