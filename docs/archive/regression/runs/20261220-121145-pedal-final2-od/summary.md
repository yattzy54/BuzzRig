# Регрессия OD — pedal-final2-od

Запуск 20261220-121145, backend `plugin`, бинарник `/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.final` (SHA-256 `8e28f73136e8bc3b…`).
Кейсов: 32 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | level_law_db | 6.01 | 6.02 | 0.01 | |Δ|≤0.5 | pass |
| plugin | level_law_db | 9.53 | 9.54 | 0.01 | |Δ|≤0.5 | pass |
| plugin | level_law_db | 12.03 | 12.04 | 0.01 | |Δ|≤0.5 | pass |
| plugin | level_law_db | 6.01 | 6.02 | 0.01 | |Δ|≤0.5 | pass |
| plugin | level_law_db | 9.53 | 9.54 | 0.01 | |Δ|≤0.5 | pass |
| plugin | level_law_db | 12.03 | 12.04 | 0.01 | |Δ|≤0.5 | pass |
| plugin | tone_direction_db | 15.99 | 16.13 | 0.14 | знак как у эталона, |cand|≥1 | pass |
| plugin | tone_direction_db | 15.44 | 16.14 | 0.70 | знак как у эталона, |cand|≥1 | pass |
| plugin | tone_direction_db | 15.33 | 16.11 | 0.78 | знак как у эталона, |cand|≥1 | pass |
| plugin | even_h2_max_dbc | -17.54 | -30.44 | -12.90 | ≥-50 | pass |
| plugin | failed_points | 0.00 | 0.00 | 0.00 | 0 из 44 | pass |

## Агрегаты OD по точкам

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| * | drive 0.25, level 0.5 | level_law_db | 6.01 | 6.02 | 0.01 | |Δ|≤0.5 | pass |
| * | drive 0.25, level 0.75 | level_law_db | 9.53 | 9.54 | 0.01 | |Δ|≤0.5 | pass |
| * | drive 0.25, level 1 | level_law_db | 12.03 | 12.04 | 0.01 | |Δ|≤0.5 | pass |
| * | drive 0.75, level 0.5 | level_law_db | 6.01 | 6.02 | 0.01 | |Δ|≤0.5 | pass |
| * | drive 0.75, level 0.75 | level_law_db | 9.53 | 9.54 | 0.01 | |Δ|≤0.5 | pass |
| * | drive 0.75, level 1 | level_law_db | 12.03 | 12.04 | 0.01 | |Δ|≤0.5 | pass |
| * | drive 0 | tone_direction_db | 15.99 | 16.13 | 0.14 | знак как у эталона, |cand|≥1 | pass |
| * | drive 0.5 | tone_direction_db | 15.44 | 16.14 | 0.70 | знак как у эталона, |cand|≥1 | pass |
| * | drive 1 | tone_direction_db | 15.33 | 16.11 | 0.78 | знак как у эталона, |cand|≥1 | pass |
| * | S3 220/1000 Hz | even_h2_max_dbc | -17.54 | -30.44 | -12.90 | ≥-50 | pass |
| * | * | failed_points | 0.00 | 0.00 | 0.00 | 0 из 44 | pass |

## Кейсы OD

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| pedal_17_0_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_0 | L | level_delta_db | -28.88 | -27.77 | 1.11 | info |  |
| pedal_17_0_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.98 | 0.98 | info |  |
| pedal_17_0_0 | S3 | thd_delta_median_db | 0.00 | 2.12 | 2.12 | info |  |
| pedal_17_0_0 | 220Hz −60→−3 | compression_db | -6.82 | -8.06 | -1.24 | info |  |
| pedal_17_0_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_0.5 | L | level_delta_db | -26.88 | -26.78 | 0.10 | info |  |
| pedal_17_0_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.52 | 1.52 | info |  |
| pedal_17_0_0.5 | S3 | thd_delta_median_db | 0.00 | 2.61 | 2.61 | info |  |
| pedal_17_0_0.5 | 220Hz −60→−3 | compression_db | -6.81 | -8.06 | -1.25 | info |  |
| pedal_17_0_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_1 | L | level_delta_db | -23.06 | -26.46 | -3.40 | info |  |
| pedal_17_0_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 2.71 | 2.71 | info |  |
| pedal_17_0_1 | S3 | thd_delta_median_db | 0.00 | 1.21 | 1.21 | info |  |
| pedal_17_0_1 | 220Hz −60→−3 | compression_db | -6.77 | -8.06 | -1.29 | info |  |
| pedal_17_0_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_S4_-18 | L | level_delta_db | -30.96 | -30.37 | 0.59 | info |  |
| pedal_17_0_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_S5 | L | level_delta_db | -26.88 | -27.48 | -0.60 | info |  |
| pedal_17_0_S5 | S5 | imd_abs_delta_median_db | 0.00 | 5.46 | 5.46 | info |  |
| pedal_17_0.5_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_0 | L | level_delta_db | -28.27 | -27.36 | 0.91 | info |  |
| pedal_17_0.5_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.08 | 1.08 | info |  |
| pedal_17_0.5_0 | S3 | thd_delta_median_db | 0.00 | -1.50 | -1.50 | info |  |
| pedal_17_0.5_0 | 220Hz −60→−3 | compression_db | -28.52 | -28.28 | 0.24 | info |  |
| pedal_17_0.5_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_0.5 | L | level_delta_db | -26.38 | -26.39 | -0.01 | info |  |
| pedal_17_0.5_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.34 | 1.34 | info |  |
| pedal_17_0.5_0.5 | S3 | thd_delta_median_db | 0.00 | 0.17 | 0.17 | info |  |
| pedal_17_0.5_0.5 | 220Hz −60→−3 | compression_db | -28.50 | -28.27 | 0.23 | info |  |
| pedal_17_0.5_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_1 | L | level_delta_db | -22.71 | -26.08 | -3.37 | info |  |
| pedal_17_0.5_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.87 | 1.87 | info |  |
| pedal_17_0.5_1 | S3 | thd_delta_median_db | 0.00 | -0.86 | -0.86 | info |  |
| pedal_17_0.5_1 | 220Hz −60→−3 | compression_db | -28.45 | -28.27 | 0.18 | info |  |
| pedal_17_0.5_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_S4_-18 | L | level_delta_db | -29.67 | -29.42 | 0.26 | info |  |
| pedal_17_0.5_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_S5 | L | level_delta_db | -25.90 | -26.62 | -0.72 | info |  |
| pedal_17_0.5_S5 | S5 | imd_abs_delta_median_db | 0.00 | 4.13 | 4.13 | info |  |
| pedal_17_1_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_1_0 | L | level_delta_db | -28.22 | -27.30 | 0.92 | info |  |
| pedal_17_1_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.09 | 1.09 | info |  |
| pedal_17_1_0 | S3 | thd_delta_median_db | 0.00 | -1.21 | -1.21 | info |  |
| pedal_17_1_0 | 220Hz −60→−3 | compression_db | -32.79 | -32.79 | -0.00 | info |  |
| pedal_17_1_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_1_0.5 | L | level_delta_db | -26.34 | -26.34 | -0.00 | info |  |
| pedal_17_1_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.32 | 1.32 | info |  |
| pedal_17_1_0.5 | S3 | thd_delta_median_db | 0.00 | 0.60 | 0.60 | info |  |
| pedal_17_1_0.5 | 220Hz −60→−3 | compression_db | -32.78 | -32.78 | 0.00 | info |  |
| pedal_17_1_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_1_1 | L | level_delta_db | -22.68 | -26.03 | -3.35 | info |  |
| pedal_17_1_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.73 | 1.73 | info |  |
| pedal_17_1_1 | S3 | thd_delta_median_db | 0.00 | -0.32 | -0.32 | info |  |
| pedal_17_1_1 | 220Hz −60→−3 | compression_db | -32.75 | -32.78 | -0.03 | info |  |
| pedal_17_1_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_1_S4_-18 | L | level_delta_db | -29.60 | -29.37 | 0.23 | info |  |
| pedal_17_1_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_1_S5 | L | level_delta_db | -25.86 | -26.57 | -0.71 | info |  |
| pedal_17_1_S5 | S5 | imd_abs_delta_median_db | 0.00 | 3.99 | 3.99 | info |  |
| pedal_17_0.25_level_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.25_level_0 | L | level_delta_db | -240.00 | -240.00 | 0.00 | info |  |
| pedal_17_0.25_level_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | — | — | info |  |
| pedal_17_0.25_level_0 | 220Hz −60→−3 | compression_db | -57.00 | -57.00 | 0.00 | info |  |
| pedal_17_0.25_level_0 | S3 | level0_silence_dbfs | -240.00 | -240.00 | 0.00 | ≤-100 | pass |
| pedal_17_0.25_level_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.25_level_0.25 | L | level_delta_db | -32.45 | -32.47 | -0.02 | info |  |
| pedal_17_0.25_level_0.25 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.45 | 1.45 | info |  |
| pedal_17_0.25_level_0.25 | S3 | thd_delta_median_db | 0.00 | -0.17 | -0.17 | info |  |
| pedal_17_0.25_level_0.25 | 220Hz −60→−3 | compression_db | -23.53 | -23.90 | -0.37 | info |  |
| pedal_17_0.25_level_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.25_level_0.5 | L | level_delta_db | -26.44 | -26.45 | -0.01 | info |  |
| pedal_17_0.25_level_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.45 | 1.45 | info |  |
| pedal_17_0.25_level_0.5 | S3 | thd_delta_median_db | 0.00 | -0.17 | -0.17 | info |  |
| pedal_17_0.25_level_0.5 | 220Hz −60→−3 | compression_db | -23.53 | -23.90 | -0.37 | info |  |
| pedal_17_0.25_level_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.25_level_0.75 | L | level_delta_db | -22.92 | -22.93 | -0.01 | info |  |
| pedal_17_0.25_level_0.75 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.45 | 1.45 | info |  |
| pedal_17_0.25_level_0.75 | S3 | thd_delta_median_db | 0.00 | -0.17 | -0.17 | info |  |
| pedal_17_0.25_level_0.75 | 220Hz −60→−3 | compression_db | -23.53 | -23.90 | -0.37 | info |  |
| pedal_17_0.25_level_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.25_level_1 | L | level_delta_db | -20.41 | -20.43 | -0.01 | info |  |
| pedal_17_0.25_level_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.45 | 1.45 | info |  |
| pedal_17_0.25_level_1 | S3 | thd_delta_median_db | 0.00 | -0.17 | -0.17 | info |  |
| pedal_17_0.25_level_1 | 220Hz −60→−3 | compression_db | -23.53 | -23.90 | -0.37 | info |  |
| pedal_17_0.75_level_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.75_level_0 | L | level_delta_db | -240.00 | -240.00 | 0.00 | info |  |
| pedal_17_0.75_level_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | — | — | info |  |
| pedal_17_0.75_level_0 | 220Hz −60→−3 | compression_db | -57.00 | -57.00 | 0.00 | info |  |
| pedal_17_0.75_level_0 | S3 | level0_silence_dbfs | -240.00 | -240.00 | 0.00 | ≤-100 | pass |
| pedal_17_0.75_level_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.75_level_0.25 | L | level_delta_db | -32.36 | -32.38 | -0.02 | info |  |
| pedal_17_0.75_level_0.25 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.33 | 1.33 | info |  |
| pedal_17_0.75_level_0.25 | S3 | thd_delta_median_db | 0.00 | 0.11 | 0.11 | info |  |
| pedal_17_0.75_level_0.25 | 220Hz −60→−3 | compression_db | -31.15 | -30.91 | 0.24 | info |  |
| pedal_17_0.75_level_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.75_level_0.5 | L | level_delta_db | -26.35 | -26.36 | -0.01 | info |  |
| pedal_17_0.75_level_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.33 | 1.33 | info |  |
| pedal_17_0.75_level_0.5 | S3 | thd_delta_median_db | 0.00 | 0.11 | 0.11 | info |  |
| pedal_17_0.75_level_0.5 | 220Hz −60→−3 | compression_db | -31.15 | -30.91 | 0.24 | info |  |
| pedal_17_0.75_level_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.75_level_0.75 | L | level_delta_db | -22.83 | -22.84 | -0.00 | info |  |
| pedal_17_0.75_level_0.75 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.33 | 1.33 | info |  |
| pedal_17_0.75_level_0.75 | S3 | thd_delta_median_db | 0.00 | 0.11 | 0.11 | info |  |
| pedal_17_0.75_level_0.75 | 220Hz −60→−3 | compression_db | -31.15 | -30.91 | 0.24 | info |  |
| pedal_17_0.75_level_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.75_level_1 | L | level_delta_db | -20.33 | -20.34 | -0.01 | info |  |
| pedal_17_0.75_level_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.33 | 1.33 | info |  |
| pedal_17_0.75_level_1 | S3 | thd_delta_median_db | 0.00 | 0.11 | 0.11 | info |  |
| pedal_17_0.75_level_1 | 220Hz −60→−3 | compression_db | -31.15 | -30.91 | 0.24 | info |  |
| od_mid_A01 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| od_mid_A01 | L | level_delta_db | -36.48 | -36.03 | 0.45 | info |  |
| od_mid_A02 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| od_mid_A02 | L | level_delta_db | -31.14 | -31.58 | -0.44 | info |  |
| od_mid_A03 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| od_mid_A03 | L | level_delta_db | -29.47 | -30.06 | -0.59 | info |  |
| od_mid_A04 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| od_mid_A04 | L | level_delta_db | -33.13 | -32.31 | 0.82 | info |  |
| od_mid_A05 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| od_mid_A05 | L | level_delta_db | -36.30 | -36.05 | 0.24 | info |  |
| od_mid_A06 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| od_mid_A06 | L | level_delta_db | -29.70 | -30.16 | -0.46 | info |  |
| od_alloc_check | processBlock | alloc_new_calls | 0.00 | 0.00 | 0.00 | ≤0 | pass |

## Непройденные точки (0)

Нет.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
