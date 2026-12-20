# Регрессия Reverb — plugin-reverb-v2

Запуск 20261219-153927, backend `plugin`, бинарник `build/buzzrig_render` (SHA-256 `cec5cc78eef36f45…`).
Кейсов: 10 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | rev_dark_hf_delta_db | -4.29 | -8.89 | -4.60 | ≤-2 | pass |
| plugin | rev_dark_rt60_8k_ratio | 1.86 | 1.60 | 0.86 | ≤0.85 | FAIL |
| plugin | failed_points | 0.00 | 1.00 | 1.00 | 0 из 15 | FAIL |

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
| reverb_0_0.5 | total | tail_level_delta_db | 0.00 | 4.54 | 4.54 | |Δ|≤ (info) |  |
| reverb_0_1 | BB | rt60_pct | 8.81 | 9.17 | 4.04 | |Δ%|≤15 | pass |
| reverb_0_1 | 125Hz | rt60_octave_pct | 8.94 | 9.93 | 11.05 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 250Hz | rt60_octave_pct | 9.52 | 10.43 | 9.52 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 500Hz | rt60_octave_pct | 9.71 | 10.37 | 6.90 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 1000Hz | rt60_octave_pct | 9.16 | 9.87 | 7.72 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 2000Hz | rt60_octave_pct | 8.04 | 8.73 | 8.48 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 4000Hz | rt60_octave_pct | 6.66 | 6.98 | 4.91 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 8000Hz | rt60_octave_pct | 5.22 | 4.72 | -9.61 | |Δ%|≤15 (info) |  |
| reverb_0_1 | 100-1000ms | window_energy_pct | 79.80 | 83.71 | 4.91 | |Δ%|≤15 | pass |
| reverb_0_1 | total | tail_level_delta_db | 0.00 | 4.15 | 4.15 | |Δ|≤ (info) |  |
| reverb_1_0.5 | BB | rt60_pct | 13.91 | 15.59 | 12.14 | |Δ%|≤15 | pass |
| reverb_1_0.5 | 125Hz | rt60_octave_pct | 13.19 | 16.16 | 22.51 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 250Hz | rt60_octave_pct | 14.36 | 17.63 | 22.79 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 500Hz | rt60_octave_pct | 15.03 | 17.72 | 17.92 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 1000Hz | rt60_octave_pct | 15.03 | 16.29 | 8.44 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 2000Hz | rt60_octave_pct | 14.27 | 13.93 | -2.38 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 4000Hz | rt60_octave_pct | 11.91 | 10.67 | -10.39 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 8000Hz | rt60_octave_pct | 7.58 | 7.16 | -5.60 | |Δ%|≤15 (info) |  |
| reverb_1_0.5 | 100-1000ms | window_energy_pct | 80.12 | 70.99 | -11.39 | |Δ%|≤15 | pass |
| reverb_1_0.5 | total | tail_level_delta_db | 0.00 | 4.60 | 4.60 | |Δ|≤ (info) |  |
| reverb_1_1 | BB | rt60_pct | 25.97 | 26.83 | 3.31 | |Δ%|≤15 | pass |
| reverb_1_1 | 125Hz | rt60_octave_pct | 22.60 | 25.49 | 12.80 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 250Hz | rt60_octave_pct | 24.82 | 28.80 | 16.03 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 500Hz | rt60_octave_pct | 26.34 | 29.78 | 13.03 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 1000Hz | rt60_octave_pct | 26.65 | 28.02 | 5.14 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 2000Hz | rt60_octave_pct | 26.24 | 23.44 | -10.68 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 4000Hz | rt60_octave_pct | 23.86 | 17.31 | -27.46 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 8000Hz | rt60_octave_pct | 16.00 | 10.77 | -32.69 | |Δ%|≤15 (info) |  |
| reverb_1_1 | 100-1000ms | window_energy_pct | 64.92 | 56.85 | -12.44 | |Δ%|≤15 | pass |
| reverb_1_1 | total | tail_level_delta_db | 0.00 | 4.61 | 4.61 | |Δ|≤ (info) |  |

## Непройденные точки (0)

Нет.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
