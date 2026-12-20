# Регрессия EQ — audit-mode2

Запуск 20261220-131732, backend `plugin`, бинарник `build/buzzrig_render` (SHA-256 `0f0f519cd9d4daea…`).
Кейсов: 45 (^(eq_flat|eq_1(?:09|1[0-7])_[+-](?:06|12)|eq_11[89]_[\d.]+)$), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | curve_rms_error_db | 0.00 | 5.41 | 5.41 | ≤0.5 [65–8000 Hz] | FAIL |
| plugin | failed_points | 0.00 | 36.00 | 36.00 | 0 из 89 | FAIL |

## Кейсы EQ

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| eq_flat | 65-8k | curve_rms_error_db | 0.00 | 0.00 | 0.00 | ≤0.5 [65–8000 Hz] | pass |
| eq_109_-12 | 65-8k | curve_rms_error_db | 0.00 | 0.72 | 0.72 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_109_-12 | 65Hz | band_peak_gain_db | -6.33 | -6.54 | -0.22 | |Δ|≤0.5 | pass |
| eq_109_-06 | 65-8k | curve_rms_error_db | 0.00 | 0.26 | 0.26 | ≤0.5 [65–8000 Hz] | pass |
| eq_109_-06 | 65Hz | band_peak_gain_db | -3.18 | -3.28 | -0.09 | |Δ|≤0.5 | pass |
| eq_109_+06 | 65-8k | curve_rms_error_db | 0.00 | 0.26 | 0.26 | ≤0.5 [65–8000 Hz] | pass |
| eq_109_+06 | 65Hz | band_peak_gain_db | 3.18 | 3.28 | 0.10 | |Δ|≤0.5 | pass |
| eq_109_+12 | 65-8k | curve_rms_error_db | 0.00 | 0.72 | 0.72 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_109_+12 | 65Hz | band_peak_gain_db | 6.32 | 6.54 | 0.22 | |Δ|≤0.5 | pass |
| eq_110_-12 | 65-8k | curve_rms_error_db | 0.00 | 3.45 | 3.45 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_110_-12 | 125Hz | band_peak_gain_db | -11.99 | -11.71 | 0.27 | |Δ|≤0.5 | pass |
| eq_110_-06 | 65-8k | curve_rms_error_db | 0.00 | 1.24 | 1.24 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_110_-06 | 125Hz | band_peak_gain_db | -6.00 | -5.97 | 0.03 | |Δ|≤0.5 | pass |
| eq_110_+06 | 65-8k | curve_rms_error_db | 0.00 | 1.24 | 1.24 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_110_+06 | 125Hz | band_peak_gain_db | 5.99 | 5.97 | -0.03 | |Δ|≤0.5 | pass |
| eq_110_+12 | 65-8k | curve_rms_error_db | 0.00 | 3.45 | 3.45 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_110_+12 | 125Hz | band_peak_gain_db | 11.99 | 11.71 | -0.27 | |Δ|≤0.5 | pass |
| eq_111_-12 | 65-8k | curve_rms_error_db | 0.00 | 3.87 | 3.87 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_111_-12 | 250Hz | band_peak_gain_db | -11.99 | -11.82 | 0.17 | |Δ|≤0.5 | pass |
| eq_111_-06 | 65-8k | curve_rms_error_db | 0.00 | 1.47 | 1.47 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_111_-06 | 250Hz | band_peak_gain_db | -6.00 | -5.98 | 0.02 | |Δ|≤0.5 | pass |
| eq_111_+06 | 65-8k | curve_rms_error_db | 0.00 | 1.47 | 1.47 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_111_+06 | 250Hz | band_peak_gain_db | 6.00 | 5.98 | -0.02 | |Δ|≤0.5 | pass |
| eq_111_+12 | 65-8k | curve_rms_error_db | 0.00 | 3.87 | 3.87 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_111_+12 | 250Hz | band_peak_gain_db | 11.99 | 11.82 | -0.17 | |Δ|≤0.5 | pass |
| eq_112_-12 | 65-8k | curve_rms_error_db | 0.00 | 3.89 | 3.89 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_112_-12 | 500Hz | band_peak_gain_db | -11.99 | -11.74 | 0.25 | |Δ|≤0.5 | pass |
| eq_112_-06 | 65-8k | curve_rms_error_db | 0.00 | 1.48 | 1.48 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_112_-06 | 500Hz | band_peak_gain_db | -6.00 | -5.97 | 0.03 | |Δ|≤0.5 | pass |
| eq_112_+06 | 65-8k | curve_rms_error_db | 0.00 | 1.48 | 1.48 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_112_+06 | 500Hz | band_peak_gain_db | 6.00 | 5.97 | -0.03 | |Δ|≤0.5 | pass |
| eq_112_+12 | 65-8k | curve_rms_error_db | 0.00 | 3.89 | 3.89 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_112_+12 | 500Hz | band_peak_gain_db | 11.99 | 11.74 | -0.25 | |Δ|≤0.5 | pass |
| eq_113_-12 | 65-8k | curve_rms_error_db | 0.00 | 3.88 | 3.88 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_113_-12 | 1000Hz | band_peak_gain_db | -11.99 | -11.74 | 0.25 | |Δ|≤0.5 | pass |
| eq_113_-06 | 65-8k | curve_rms_error_db | 0.00 | 1.48 | 1.48 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_113_-06 | 1000Hz | band_peak_gain_db | -6.00 | -5.97 | 0.03 | |Δ|≤0.5 | pass |
| eq_113_+06 | 65-8k | curve_rms_error_db | 0.00 | 1.48 | 1.48 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_113_+06 | 1000Hz | band_peak_gain_db | 6.00 | 5.97 | -0.03 | |Δ|≤0.5 | pass |
| eq_113_+12 | 65-8k | curve_rms_error_db | 0.00 | 3.88 | 3.88 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_113_+12 | 1000Hz | band_peak_gain_db | 11.99 | 11.74 | -0.25 | |Δ|≤0.5 | pass |
| eq_114_-12 | 65-8k | curve_rms_error_db | 0.00 | 3.84 | 3.84 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_114_-12 | 2000Hz | band_peak_gain_db | -11.99 | -11.76 | 0.24 | |Δ|≤0.5 | pass |
| eq_114_-06 | 65-8k | curve_rms_error_db | 0.00 | 1.46 | 1.46 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_114_-06 | 2000Hz | band_peak_gain_db | -6.00 | -5.97 | 0.03 | |Δ|≤0.5 | pass |
| eq_114_+06 | 65-8k | curve_rms_error_db | 0.00 | 1.46 | 1.46 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_114_+06 | 2000Hz | band_peak_gain_db | 6.00 | 5.97 | -0.03 | |Δ|≤0.5 | pass |
| eq_114_+12 | 65-8k | curve_rms_error_db | 0.00 | 3.84 | 3.84 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_114_+12 | 2000Hz | band_peak_gain_db | 11.99 | 11.76 | -0.24 | |Δ|≤0.5 | pass |
| eq_115_-12 | 65-8k | curve_rms_error_db | 0.00 | 3.59 | 3.59 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_115_-12 | 4000Hz | band_peak_gain_db | -11.99 | -11.74 | 0.25 | |Δ|≤0.5 | pass |
| eq_115_-06 | 65-8k | curve_rms_error_db | 0.00 | 1.35 | 1.35 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_115_-06 | 4000Hz | band_peak_gain_db | -6.00 | -5.97 | 0.03 | |Δ|≤0.5 | pass |
| eq_115_+06 | 65-8k | curve_rms_error_db | 0.00 | 1.35 | 1.35 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_115_+06 | 4000Hz | band_peak_gain_db | 6.00 | 5.97 | -0.03 | |Δ|≤0.5 | pass |
| eq_115_+12 | 65-8k | curve_rms_error_db | 0.00 | 3.59 | 3.59 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_115_+12 | 4000Hz | band_peak_gain_db | 11.99 | 11.74 | -0.25 | |Δ|≤0.5 | pass |
| eq_116_-12 | 65-8k | curve_rms_error_db | 0.00 | 2.54 | 2.54 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_116_-12 | 8000Hz | band_peak_gain_db | -11.99 | -11.72 | 0.27 | |Δ|≤0.5 | pass |
| eq_116_-06 | 65-8k | curve_rms_error_db | 0.00 | 0.93 | 0.93 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_116_-06 | 8000Hz | band_peak_gain_db | -6.00 | -5.97 | 0.03 | |Δ|≤0.5 | pass |
| eq_116_+06 | 65-8k | curve_rms_error_db | 0.00 | 0.93 | 0.93 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_116_+06 | 8000Hz | band_peak_gain_db | 6.00 | 5.97 | -0.03 | |Δ|≤0.5 | pass |
| eq_116_+12 | 65-8k | curve_rms_error_db | 0.00 | 2.54 | 2.54 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_116_+12 | 8000Hz | band_peak_gain_db | 11.99 | 11.72 | -0.27 | |Δ|≤0.5 | pass |
| eq_117_-12 | 65-8k | curve_rms_error_db | 0.00 | 0.16 | 0.16 | ≤0.5 [65–8000 Hz] | pass |
| eq_117_-12 | 16000Hz | band_peak_gain_db | -6.40 | -6.67 | -0.27 | |Δ|≤0.5 | pass |
| eq_117_-06 | 65-8k | curve_rms_error_db | 0.00 | 0.05 | 0.05 | ≤0.5 [65–8000 Hz] | pass |
| eq_117_-06 | 16000Hz | band_peak_gain_db | -3.22 | -3.34 | -0.12 | |Δ|≤0.5 | pass |
| eq_117_+06 | 65-8k | curve_rms_error_db | 0.00 | 0.05 | 0.05 | ≤0.5 [65–8000 Hz] | pass |
| eq_117_+06 | 16000Hz | band_peak_gain_db | 3.22 | 3.34 | 0.12 | |Δ|≤0.5 | pass |
| eq_117_+12 | 65-8k | curve_rms_error_db | 0.00 | 0.16 | 0.16 | ≤0.5 [65–8000 Hz] | pass |
| eq_117_+12 | 16000Hz | band_peak_gain_db | 6.40 | 6.67 | 0.27 | |Δ|≤0.5 | pass |
| eq_118_0.25 | 65-8k | curve_rms_error_db | 0.00 | 0.14 | 0.14 | ≤0.5 [65–8000 Hz] | pass |
| eq_118_0.25 | fc | filter_fc_pct | 67.67 | 67.94 | 0.40 | |Δ%|≤5 | pass |
| eq_118_0.25 | slope | filter_slope_db_oct | -9.35 | -15.23 | -5.88 | |Δ|≤ (info) |  |
| eq_118_0.5 | 65-8k | curve_rms_error_db | 0.00 | 2.06 | 2.06 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_118_0.5 | fc | filter_fc_pct | 171.09 | 170.81 | -0.16 | |Δ%|≤5 | pass |
| eq_118_0.5 | slope | filter_slope_db_oct | -9.36 | -15.20 | -5.84 | |Δ|≤ (info) |  |
| eq_118_0.75 | 65-8k | curve_rms_error_db | 0.00 | 4.48 | 4.48 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_118_0.75 | fc | filter_fc_pct | 318.28 | 318.02 | -0.08 | |Δ%|≤5 | pass |
| eq_118_0.75 | slope | filter_slope_db_oct | -9.25 | -15.03 | -5.78 | |Δ|≤ (info) |  |
| eq_118_1 | 65-8k | curve_rms_error_db | 0.00 | 5.41 | 5.41 | ≤0.5 [65–8000 Hz] | FAIL |
| eq_118_1 | fc | filter_fc_pct | 500.78 | 500.76 | -0.00 | |Δ%|≤5 | pass |
| eq_118_1 | slope | filter_slope_db_oct | -9.22 | -14.99 | -5.77 | |Δ|≤ (info) |  |
| eq_119_0 | 65-8k | curve_rms_error_db | 0.00 | 0.29 | 0.29 | ≤0.5 [65–8000 Hz] | pass |
| eq_119_0 | fc | filter_fc_pct | 997.46 | 1067.14 | 6.99 | |Δ%|≤5 | FAIL |
| eq_119_0 | slope | filter_slope_db_oct | -9.48 | -10.28 | -0.80 | |Δ|≤ (info) |  |
| eq_119_0.25 | 65-8k | curve_rms_error_db | 0.00 | 0.29 | 0.29 | ≤0.5 [65–8000 Hz] | pass |
| eq_119_0.25 | fc | filter_fc_pct | 2880.73 | 3080.44 | 6.93 | |Δ%|≤5 | FAIL |
| eq_119_0.25 | slope | filter_slope_db_oct | -9.86 | -10.76 | -0.90 | |Δ|≤ (info) |  |
| eq_119_0.5 | 65-8k | curve_rms_error_db | 0.00 | 0.21 | 0.21 | ≤0.5 [65–8000 Hz] | pass |
| eq_119_0.5 | fc | filter_fc_pct | 6970.16 | 7379.64 | 5.87 | |Δ%|≤5 | FAIL |
| eq_119_0.5 | slope | filter_slope_db_oct | -13.45 | -15.23 | -1.78 | |Δ|≤ (info) |  |
| eq_119_0.75 | 65-8k | curve_rms_error_db | 0.00 | 0.07 | 0.07 | ≤0.5 [65–8000 Hz] | pass |
| eq_119_0.75 | fc | filter_fc_pct | 12738.72 | 13273.03 | 4.19 | |Δ%|≤5 | pass |
| eq_119_0.75 | slope | filter_slope_db_oct | — | — | — | |Δ|≤ (info) |  |

## Непройденные точки (36)

| Кейс | Режим | Formant | Точка | Метрика | Эталон | Кандидат | Δ | Допуск |
|---|---|---:|---|---|---:|---:|---:|---|
| eq_118_1 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 5.41 | 5.41 | ≤0.5 [65–8000 Hz] |
| eq_118_0.75 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 4.48 | 4.48 | ≤0.5 [65–8000 Hz] |
| eq_112_-12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.89 | 3.89 | ≤0.5 [65–8000 Hz] |
| eq_112_+12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.89 | 3.89 | ≤0.5 [65–8000 Hz] |
| eq_113_+12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.88 | 3.88 | ≤0.5 [65–8000 Hz] |
| eq_113_-12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.88 | 3.88 | ≤0.5 [65–8000 Hz] |
| eq_111_-12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.87 | 3.87 | ≤0.5 [65–8000 Hz] |
| eq_111_+12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.87 | 3.87 | ≤0.5 [65–8000 Hz] |
| eq_114_+12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.84 | 3.84 | ≤0.5 [65–8000 Hz] |
| eq_114_-12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.84 | 3.84 | ≤0.5 [65–8000 Hz] |
| eq_115_+12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.59 | 3.59 | ≤0.5 [65–8000 Hz] |
| eq_115_-12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.59 | 3.59 | ≤0.5 [65–8000 Hz] |
| eq_110_-12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.45 | 3.45 | ≤0.5 [65–8000 Hz] |
| eq_110_+12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 3.45 | 3.45 | ≤0.5 [65–8000 Hz] |
| eq_116_+12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 2.54 | 2.54 | ≤0.5 [65–8000 Hz] |
| eq_116_-12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 2.54 | 2.54 | ≤0.5 [65–8000 Hz] |
| eq_118_0.5 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 2.06 | 2.06 | ≤0.5 [65–8000 Hz] |
| eq_112_-06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 1.48 | 1.48 | ≤0.5 [65–8000 Hz] |
| eq_112_+06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 1.48 | 1.48 | ≤0.5 [65–8000 Hz] |
| eq_113_+06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 1.48 | 1.48 | ≤0.5 [65–8000 Hz] |
| eq_113_-06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 1.48 | 1.48 | ≤0.5 [65–8000 Hz] |
| eq_111_-06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 1.47 | 1.47 | ≤0.5 [65–8000 Hz] |
| eq_111_+06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 1.47 | 1.47 | ≤0.5 [65–8000 Hz] |
| eq_114_+06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 1.46 | 1.46 | ≤0.5 [65–8000 Hz] |
| eq_114_-06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 1.46 | 1.46 | ≤0.5 [65–8000 Hz] |
| eq_115_+06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 1.35 | 1.35 | ≤0.5 [65–8000 Hz] |
| eq_115_-06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 1.35 | 1.35 | ≤0.5 [65–8000 Hz] |
| eq_110_-06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 1.24 | 1.24 | ≤0.5 [65–8000 Hz] |
| eq_110_+06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 1.24 | 1.24 | ≤0.5 [65–8000 Hz] |
| eq_116_+06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 0.93 | 0.93 | ≤0.5 [65–8000 Hz] |
| eq_116_-06 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 0.93 | 0.93 | ≤0.5 [65–8000 Hz] |
| eq_109_-12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 0.72 | 0.72 | ≤0.5 [65–8000 Hz] |
| eq_109_+12 | plugin |  | 65-8k | curve_rms_error_db | 0.00 | 0.72 | 0.72 | ≤0.5 [65–8000 Hz] |
| eq_119_0 | plugin |  | fc | filter_fc_pct | 997.46 | 1067.14 | 6.99 | |Δ%|≤5 |
| eq_119_0.25 | plugin |  | fc | filter_fc_pct | 2880.73 | 3080.44 | 6.93 | |Δ%|≤5 |
| eq_119_0.5 | plugin |  | fc | filter_fc_pct | 6970.16 | 7379.64 | 5.87 | |Δ%|≤5 |

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
