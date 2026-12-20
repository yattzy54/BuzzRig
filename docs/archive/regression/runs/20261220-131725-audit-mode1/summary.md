# Регрессия EQ — audit-mode1

Запуск 20261220-131725, backend `plugin`, бинарник `build/buzzrig_render` (SHA-256 `0f0f519cd9d4daea…`).
Кейсов: 45 (^(eq_flat|eq_1(?:09|1[0-7])_[+-](?:06|12)|eq_11[89]_[\d.]+)$), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | curve_rms_error_db | 0.00 | 3.25 | 3.25 | ≤0.5 [65–8000 Hz] | FAIL |
| plugin | failed_points | 0.00 | 28.00 | 28.00 | 0 из 89 | FAIL |

## Кейсы EQ

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| eq_flat | 65-8k | curve_rms_error_db | 0.00 | 0.00 | 0.00 | ≤0.5 [65–8000 Hz] | pass |
| eq_109_-12 | 65-8k | curve_rms_error_db | 0.00 | 0.00 | 0.00 | ≤0.5 [65–8000 Hz] | pass |
| eq_109_-12 | 65Hz | band_peak_gain_db | -6.33 | -6.33 | 0.00 | |Δ|≤0.5 | pass |
| eq_109_-06 | 65-8k | curve_rms_error_db | 0.00 | 0.00 | 0.00 | ≤0.5 [65–8000 Hz] | pass |
| eq_109_-06 | 65Hz | band_peak_gain_db | -3.18 | -3.18 | 0.00 | |Δ|≤0.5 | pass |
| eq_109_+06 | 65-8k | curve_rms_error_db | 0.00 | 0.00 | 0.00 | ≤0.5 [65–8000 Hz] | pass |
| eq_109_+06 | 65Hz | band_peak_gain_db | 3.18 | 3.18 | 0.00 | |Δ|≤0.5 | pass |
| eq_109_+12 | 65-8k | curve_rms_error_db | 0.00 | 0.00 | 0.00 | ≤0.5 [65–8000 Hz] | pass |
| eq_109_+12 | 65Hz | band_peak_gain_db | 6.32 | 6.33 | 0.00 | |Δ|≤0.5 | pass |
| eq_110_-12 | 65-8k | curve_rms_error_db | 0.00 | 2.97 | 2.97 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_110_-12 | 125Hz | band_peak_gain_db | -11.99 | -11.84 | 0.15 | |Δ|≤0.5 | pass |
| eq_110_-06 | 65-8k | curve_rms_error_db | 0.00 | 0.80 | 0.80 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_110_-06 | 125Hz | band_peak_gain_db | -6.00 | -5.98 | 0.01 | |Δ|≤0.5 | pass |
| eq_110_+06 | 65-8k | curve_rms_error_db | 0.00 | 0.80 | 0.80 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_110_+06 | 125Hz | band_peak_gain_db | 5.99 | 5.98 | -0.01 | |Δ|≤0.5 | pass |
| eq_110_+12 | 65-8k | curve_rms_error_db | 0.00 | 2.97 | 2.97 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_110_+12 | 125Hz | band_peak_gain_db | 11.99 | 11.84 | -0.15 | |Δ|≤0.5 | pass |
| eq_111_-12 | 65-8k | curve_rms_error_db | 0.00 | 3.23 | 3.23 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_111_-12 | 250Hz | band_peak_gain_db | -11.99 | -11.92 | 0.07 | |Δ|≤0.5 | pass |
| eq_111_-06 | 65-8k | curve_rms_error_db | 0.00 | 0.90 | 0.90 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_111_-06 | 250Hz | band_peak_gain_db | -6.00 | -5.99 | 0.01 | |Δ|≤0.5 | pass |
| eq_111_+06 | 65-8k | curve_rms_error_db | 0.00 | 0.90 | 0.90 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_111_+06 | 250Hz | band_peak_gain_db | 6.00 | 5.99 | -0.01 | |Δ|≤0.5 | pass |
| eq_111_+12 | 65-8k | curve_rms_error_db | 0.00 | 3.23 | 3.23 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_111_+12 | 250Hz | band_peak_gain_db | 11.99 | 11.92 | -0.07 | |Δ|≤0.5 | pass |
| eq_112_-12 | 65-8k | curve_rms_error_db | 0.00 | 3.25 | 3.25 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_112_-12 | 500Hz | band_peak_gain_db | -11.99 | -11.88 | 0.11 | |Δ|≤0.5 | pass |
| eq_112_-06 | 65-8k | curve_rms_error_db | 0.00 | 0.91 | 0.91 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_112_-06 | 500Hz | band_peak_gain_db | -6.00 | -5.99 | 0.01 | |Δ|≤0.5 | pass |
| eq_112_+06 | 65-8k | curve_rms_error_db | 0.00 | 0.91 | 0.91 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_112_+06 | 500Hz | band_peak_gain_db | 6.00 | 5.99 | -0.01 | |Δ|≤0.5 | pass |
| eq_112_+12 | 65-8k | curve_rms_error_db | 0.00 | 3.25 | 3.25 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_112_+12 | 500Hz | band_peak_gain_db | 11.99 | 11.88 | -0.11 | |Δ|≤0.5 | pass |
| eq_113_-12 | 65-8k | curve_rms_error_db | 0.00 | 3.24 | 3.24 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_113_-12 | 1000Hz | band_peak_gain_db | -11.99 | -11.88 | 0.11 | |Δ|≤0.5 | pass |
| eq_113_-06 | 65-8k | curve_rms_error_db | 0.00 | 0.91 | 0.91 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_113_-06 | 1000Hz | band_peak_gain_db | -6.00 | -5.99 | 0.01 | |Δ|≤0.5 | pass |
| eq_113_+06 | 65-8k | curve_rms_error_db | 0.00 | 0.91 | 0.91 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_113_+06 | 1000Hz | band_peak_gain_db | 6.00 | 5.99 | -0.01 | |Δ|≤0.5 | pass |
| eq_113_+12 | 65-8k | curve_rms_error_db | 0.00 | 3.24 | 3.24 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_113_+12 | 1000Hz | band_peak_gain_db | 11.99 | 11.88 | -0.11 | |Δ|≤0.5 | pass |
| eq_114_-12 | 65-8k | curve_rms_error_db | 0.00 | 3.20 | 3.20 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_114_-12 | 2000Hz | band_peak_gain_db | -11.99 | -11.89 | 0.10 | |Δ|≤0.5 | pass |
| eq_114_-06 | 65-8k | curve_rms_error_db | 0.00 | 0.90 | 0.90 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_114_-06 | 2000Hz | band_peak_gain_db | -6.00 | -5.99 | 0.01 | |Δ|≤0.5 | pass |
| eq_114_+06 | 65-8k | curve_rms_error_db | 0.00 | 0.90 | 0.90 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_114_+06 | 2000Hz | band_peak_gain_db | 6.00 | 5.99 | -0.01 | |Δ|≤0.5 | pass |
| eq_114_+12 | 65-8k | curve_rms_error_db | 0.00 | 3.20 | 3.20 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_114_+12 | 2000Hz | band_peak_gain_db | 11.99 | 11.89 | -0.10 | |Δ|≤0.5 | pass |
| eq_115_-12 | 65-8k | curve_rms_error_db | 0.00 | 2.96 | 2.96 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_115_-12 | 4000Hz | band_peak_gain_db | -11.99 | -11.88 | 0.11 | |Δ|≤0.5 | pass |
| eq_115_-06 | 65-8k | curve_rms_error_db | 0.00 | 0.81 | 0.81 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_115_-06 | 4000Hz | band_peak_gain_db | -6.00 | -5.99 | 0.01 | |Δ|≤0.5 | pass |
| eq_115_+06 | 65-8k | curve_rms_error_db | 0.00 | 0.81 | 0.81 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_115_+06 | 4000Hz | band_peak_gain_db | 6.00 | 5.99 | -0.01 | |Δ|≤0.5 | pass |
| eq_115_+12 | 65-8k | curve_rms_error_db | 0.00 | 2.96 | 2.96 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_115_+12 | 4000Hz | band_peak_gain_db | 11.99 | 11.88 | -0.11 | |Δ|≤0.5 | pass |
| eq_116_-12 | 65-8k | curve_rms_error_db | 0.00 | 2.21 | 2.21 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_116_-12 | 8000Hz | band_peak_gain_db | -11.99 | -11.84 | 0.14 | |Δ|≤0.5 | pass |
| eq_116_-06 | 65-8k | curve_rms_error_db | 0.00 | 0.63 | 0.63 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_116_-06 | 8000Hz | band_peak_gain_db | -6.00 | -5.98 | 0.01 | |Δ|≤0.5 | pass |
| eq_116_+06 | 65-8k | curve_rms_error_db | 0.00 | 0.63 | 0.63 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_116_+06 | 8000Hz | band_peak_gain_db | 6.00 | 5.98 | -0.01 | |Δ|≤0.5 | pass |
| eq_116_+12 | 65-8k | curve_rms_error_db | 0.00 | 2.21 | 2.21 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_116_+12 | 8000Hz | band_peak_gain_db | 11.99 | 11.84 | -0.14 | |Δ|≤0.5 | pass |
| eq_117_-12 | 65-8k | curve_rms_error_db | 0.00 | 0.00 | 0.00 | ≤0.5 [65–8000 Hz] | pass |
| eq_117_-12 | 16000Hz | band_peak_gain_db | -6.40 | -6.40 | -0.00 | |Δ|≤0.5 | pass |
| eq_117_-06 | 65-8k | curve_rms_error_db | 0.00 | 0.00 | 0.00 | ≤0.5 [65–8000 Hz] | pass |
| eq_117_-06 | 16000Hz | band_peak_gain_db | -3.22 | -3.22 | -0.00 | |Δ|≤0.5 | pass |
| eq_117_+06 | 65-8k | curve_rms_error_db | 0.00 | 0.00 | 0.00 | ≤0.5 [65–8000 Hz] | pass |
| eq_117_+06 | 16000Hz | band_peak_gain_db | 3.22 | 3.22 | -0.00 | |Δ|≤0.5 | pass |
| eq_117_+12 | 65-8k | curve_rms_error_db | 0.00 | 0.00 | 0.00 | ≤0.5 [65–8000 Hz] | pass |
| eq_117_+12 | 16000Hz | band_peak_gain_db | 6.40 | 6.40 | 0.00 | |Δ|≤0.5 | pass |
| eq_118_0.25 | 65-8k | curve_rms_error_db | 0.00 | 0.01 | 0.01 | ≤0.5 [65–8000 Hz] | pass |
| eq_118_0.25 | fc | filter_fc_pct | 67.67 | 67.94 | 0.41 | |Δ%|≤5 | pass |
| eq_118_0.25 | slope | filter_slope_db_oct | -9.35 | -9.36 | -0.02 | |Δ|≤ (info) |  |
| eq_118_0.5 | 65-8k | curve_rms_error_db | 0.00 | 0.01 | 0.01 | ≤0.5 [65–8000 Hz] | pass |
| eq_118_0.5 | fc | filter_fc_pct | 171.09 | 170.84 | -0.14 | |Δ%|≤5 | pass |
| eq_118_0.5 | slope | filter_slope_db_oct | -9.36 | -9.34 | 0.01 | |Δ|≤ (info) |  |
| eq_118_0.75 | 65-8k | curve_rms_error_db | 0.00 | 0.01 | 0.01 | ≤0.5 [65–8000 Hz] | pass |
| eq_118_0.75 | fc | filter_fc_pct | 318.28 | 318.09 | -0.06 | |Δ%|≤5 | pass |
| eq_118_0.75 | slope | filter_slope_db_oct | -9.25 | -9.24 | 0.01 | |Δ|≤ (info) |  |
| eq_118_1 | 65-8k | curve_rms_error_db | 0.00 | 0.00 | 0.00 | ≤0.5 [65–8000 Hz] | pass |
| eq_118_1 | fc | filter_fc_pct | 500.78 | 500.79 | 0.00 | |Δ%|≤5 | pass |
| eq_118_1 | slope | filter_slope_db_oct | -9.22 | -9.22 | -0.00 | |Δ|≤ (info) |  |
| eq_119_0 | 65-8k | curve_rms_error_db | 0.00 | 0.00 | 0.00 | ≤0.5 [65–8000 Hz] | pass |
| eq_119_0 | fc | filter_fc_pct | 997.46 | 997.46 | -0.00 | |Δ%|≤5 | pass |
| eq_119_0 | slope | filter_slope_db_oct | -9.48 | -9.48 | -0.00 | |Δ|≤ (info) |  |
| eq_119_0.25 | 65-8k | curve_rms_error_db | 0.00 | 0.01 | 0.01 | ≤0.5 [65–8000 Hz] | pass |
| eq_119_0.25 | fc | filter_fc_pct | 2880.73 | 2885.52 | 0.17 | |Δ%|≤5 | pass |
| eq_119_0.25 | slope | filter_slope_db_oct | -9.86 | -9.85 | 0.01 | |Δ|≤ (info) |  |
| eq_119_0.5 | 65-8k | curve_rms_error_db | 0.00 | 0.00 | 0.00 | ≤0.5 [65–8000 Hz] | pass |
| eq_119_0.5 | fc | filter_fc_pct | 6970.16 | 6965.72 | -0.06 | |Δ%|≤5 | pass |
| eq_119_0.5 | slope | filter_slope_db_oct | -13.45 | -13.46 | -0.01 | |Δ|≤ (info) |  |
| eq_119_0.75 | 65-8k | curve_rms_error_db | 0.00 | 0.00 | 0.00 | ≤0.5 [65–8000 Hz] | pass |
| eq_119_0.75 | fc | filter_fc_pct | 12738.72 | 12778.85 | 0.32 | |Δ%|≤5 | pass |
| eq_119_0.75 | slope | filter_slope_db_oct | — | — | — | |Δ|≤ (info) |  |

## Непройденные точки (28)

| Кейс | Режим | Formant | Точка | Метрика | Эталон | Кандидат | Δ | Допуск |
|---|---|---:|---|---|---:|---:|---:|---|
| eq_112_-12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.25 | 3.25 | ≤0.5 [65–8000 Hz] |
| eq_112_+12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.25 | 3.25 | ≤0.5 [65–8000 Hz] |
| eq_113_+12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.24 | 3.24 | ≤0.5 [65–8000 Hz] |
| eq_113_-12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.24 | 3.24 | ≤0.5 [65–8000 Hz] |
| eq_111_-12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.23 | 3.23 | ≤0.5 [65–8000 Hz] |
| eq_111_+12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.23 | 3.23 | ≤0.5 [65–8000 Hz] |
| eq_114_+12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.20 | 3.20 | ≤0.5 [65–8000 Hz] |
| eq_114_-12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.20 | 3.20 | ≤0.5 [65–8000 Hz] |
| eq_110_-12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 2.97 | 2.97 | ≤0.5 [65–8000 Hz] |
| eq_110_+12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 2.97 | 2.97 | ≤0.5 [65–8000 Hz] |
| eq_115_+12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 2.96 | 2.96 | ≤0.5 [65–8000 Hz] |
| eq_115_-12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 2.96 | 2.96 | ≤0.5 [65–8000 Hz] |
| eq_116_+12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 2.21 | 2.21 | ≤0.5 [65–8000 Hz] |
| eq_116_-12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 2.21 | 2.21 | ≤0.5 [65–8000 Hz] |
| eq_112_-06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 0.91 | 0.91 | ≤0.5 [65–8000 Hz] |
| eq_112_+06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 0.91 | 0.91 | ≤0.5 [65–8000 Hz] |
| eq_113_+06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 0.91 | 0.91 | ≤0.5 [65–8000 Hz] |
| eq_113_-06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 0.91 | 0.91 | ≤0.5 [65–8000 Hz] |
| eq_111_-06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 0.90 | 0.90 | ≤0.5 [65–8000 Hz] |
| eq_111_+06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 0.90 | 0.90 | ≤0.5 [65–8000 Hz] |
| eq_114_+06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 0.90 | 0.90 | ≤0.5 [65–8000 Hz] |
| eq_114_-06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 0.90 | 0.90 | ≤0.5 [65–8000 Hz] |
| eq_115_+06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 0.81 | 0.81 | ≤0.5 [65–8000 Hz] |
| eq_115_-06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 0.81 | 0.81 | ≤0.5 [65–8000 Hz] |
| eq_110_-06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 0.80 | 0.80 | ≤0.5 [65–8000 Hz] |
| eq_110_+06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 0.80 | 0.80 | ≤0.5 [65–8000 Hz] |
| eq_116_+06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 0.63 | 0.63 | ≤0.5 [65–8000 Hz] |
| eq_116_-06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 0.63 | 0.63 | ≤0.5 [65–8000 Hz] |

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
