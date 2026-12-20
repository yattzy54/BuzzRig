# Регрессия OD — pedal-od

Запуск 20261220-115826, backend `plugin`, бинарник `/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.drt` (SHA-256 `c221d371dc063f69…`).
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
| plugin | tone_direction_db | 15.99 | 16.05 | 0.06 | знак как у эталона, |cand|≥1 | pass |
| plugin | tone_direction_db | 15.44 | 15.24 | -0.20 | знак как у эталона, |cand|≥1 | pass |
| plugin | tone_direction_db | 15.33 | 15.15 | -0.18 | знак как у эталона, |cand|≥1 | pass |
| plugin | even_h2_max_dbc | -17.54 | -30.45 | -12.92 | ≥-50 | pass |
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
| * | drive 0 | tone_direction_db | 15.99 | 16.05 | 0.06 | знак как у эталона, |cand|≥1 | pass |
| * | drive 0.5 | tone_direction_db | 15.44 | 15.24 | -0.20 | знак как у эталона, |cand|≥1 | pass |
| * | drive 1 | tone_direction_db | 15.33 | 15.15 | -0.18 | знак как у эталона, |cand|≥1 | pass |
| * | S3 220/1000 Hz | even_h2_max_dbc | -17.54 | -30.45 | -12.92 | ≥-50 | pass |
| * | * | failed_points | 0.00 | 0.00 | 0.00 | 0 из 44 | pass |

## Кейсы OD

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| pedal_17_0_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_0 | L | level_delta_db | -28.88 | -27.65 | 1.23 | info |  |
| pedal_17_0_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.93 | 0.93 | info |  |
| pedal_17_0_0 | S3 | thd_delta_median_db | 0.00 | 1.96 | 1.96 | info |  |
| pedal_17_0_0 | 220Hz −60→−3 | compression_db | -6.82 | -8.08 | -1.26 | info |  |
| pedal_17_0_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_0.5 | L | level_delta_db | -26.88 | -26.68 | 0.19 | info |  |
| pedal_17_0_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.43 | 1.43 | info |  |
| pedal_17_0_0.5 | S3 | thd_delta_median_db | 0.00 | 2.57 | 2.57 | info |  |
| pedal_17_0_0.5 | 220Hz −60→−3 | compression_db | -6.81 | -8.08 | -1.27 | info |  |
| pedal_17_0_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_1 | L | level_delta_db | -23.06 | -26.37 | -3.31 | info |  |
| pedal_17_0_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 2.93 | 2.93 | info |  |
| pedal_17_0_1 | S3 | thd_delta_median_db | 0.00 | 1.20 | 1.20 | info |  |
| pedal_17_0_1 | 220Hz −60→−3 | compression_db | -6.77 | -8.08 | -1.31 | info |  |
| pedal_17_0_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_S4_-18 | L | level_delta_db | -30.96 | -30.28 | 0.68 | info |  |
| pedal_17_0_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_S5 | L | level_delta_db | -26.88 | -27.39 | -0.50 | info |  |
| pedal_17_0_S5 | S5 | imd_abs_delta_median_db | 0.00 | 5.45 | 5.45 | info |  |
| pedal_17_0.5_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_0 | L | level_delta_db | -28.27 | -27.23 | 1.04 | info |  |
| pedal_17_0.5_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.20 | 1.20 | info |  |
| pedal_17_0.5_0 | S3 | thd_delta_median_db | 0.00 | -1.57 | -1.57 | info |  |
| pedal_17_0.5_0 | 220Hz −60→−3 | compression_db | -28.52 | -28.24 | 0.28 | info |  |
| pedal_17_0.5_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_0.5 | L | level_delta_db | -26.38 | -26.28 | 0.09 | info |  |
| pedal_17_0.5_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.56 | 1.56 | info |  |
| pedal_17_0.5_0.5 | S3 | thd_delta_median_db | 0.00 | -0.17 | -0.17 | info |  |
| pedal_17_0.5_0.5 | 220Hz −60→−3 | compression_db | -28.50 | -28.23 | 0.27 | info |  |
| pedal_17_0.5_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_1 | L | level_delta_db | -22.71 | -25.98 | -3.28 | info |  |
| pedal_17_0.5_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.98 | 1.98 | info |  |
| pedal_17_0.5_1 | S3 | thd_delta_median_db | 0.00 | -1.14 | -1.14 | info |  |
| pedal_17_0.5_1 | 220Hz −60→−3 | compression_db | -28.45 | -28.23 | 0.22 | info |  |
| pedal_17_0.5_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_S4_-18 | L | level_delta_db | -29.67 | -29.22 | 0.45 | info |  |
| pedal_17_0.5_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_S5 | L | level_delta_db | -25.90 | -26.53 | -0.62 | info |  |
| pedal_17_0.5_S5 | S5 | imd_abs_delta_median_db | 0.00 | 4.09 | 4.09 | info |  |
| pedal_17_1_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_1_0 | L | level_delta_db | -28.22 | -27.17 | 1.05 | info |  |
| pedal_17_1_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.25 | 1.25 | info |  |
| pedal_17_1_0 | S3 | thd_delta_median_db | 0.00 | -1.38 | -1.38 | info |  |
| pedal_17_1_0 | 220Hz −60→−3 | compression_db | -32.79 | -32.75 | 0.04 | info |  |
| pedal_17_1_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_1_0.5 | L | level_delta_db | -26.34 | -26.23 | 0.10 | info |  |
| pedal_17_1_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.42 | 1.42 | info |  |
| pedal_17_1_0.5 | S3 | thd_delta_median_db | 0.00 | 0.47 | 0.47 | info |  |
| pedal_17_1_0.5 | 220Hz −60→−3 | compression_db | -32.78 | -32.74 | 0.05 | info |  |
| pedal_17_1_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_1_1 | L | level_delta_db | -22.68 | -25.93 | -3.25 | info |  |
| pedal_17_1_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.62 | 1.62 | info |  |
| pedal_17_1_1 | S3 | thd_delta_median_db | 0.00 | -0.47 | -0.47 | info |  |
| pedal_17_1_1 | 220Hz −60→−3 | compression_db | -32.75 | -32.73 | 0.02 | info |  |
| pedal_17_1_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_1_S4_-18 | L | level_delta_db | -29.60 | -29.18 | 0.42 | info |  |
| pedal_17_1_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_1_S5 | L | level_delta_db | -25.86 | -26.48 | -0.62 | info |  |
| pedal_17_1_S5 | S5 | imd_abs_delta_median_db | 0.00 | 3.91 | 3.91 | info |  |
| pedal_17_0.25_level_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.25_level_0 | L | level_delta_db | -240.00 | -240.00 | 0.00 | info |  |
| pedal_17_0.25_level_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | — | — | info |  |
| pedal_17_0.25_level_0 | 220Hz −60→−3 | compression_db | -57.00 | -57.00 | 0.00 | info |  |
| pedal_17_0.25_level_0 | S3 | level0_silence_dbfs | -240.00 | -240.00 | 0.00 | ≤-100 | pass |
| pedal_17_0.25_level_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.25_level_0.25 | L | level_delta_db | -32.45 | -32.36 | 0.08 | info |  |
| pedal_17_0.25_level_0.25 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.52 | 1.52 | info |  |
| pedal_17_0.25_level_0.25 | S3 | thd_delta_median_db | 0.00 | -0.37 | -0.37 | info |  |
| pedal_17_0.25_level_0.25 | 220Hz −60→−3 | compression_db | -23.53 | -23.87 | -0.33 | info |  |
| pedal_17_0.25_level_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.25_level_0.5 | L | level_delta_db | -26.44 | -26.34 | 0.09 | info |  |
| pedal_17_0.25_level_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.54 | 1.54 | info |  |
| pedal_17_0.25_level_0.5 | S3 | thd_delta_median_db | 0.00 | -0.37 | -0.37 | info |  |
| pedal_17_0.25_level_0.5 | 220Hz −60→−3 | compression_db | -23.53 | -23.87 | -0.33 | info |  |
| pedal_17_0.25_level_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.25_level_0.75 | L | level_delta_db | -22.92 | -22.82 | 0.10 | info |  |
| pedal_17_0.25_level_0.75 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.54 | 1.54 | info |  |
| pedal_17_0.25_level_0.75 | S3 | thd_delta_median_db | 0.00 | -0.37 | -0.37 | info |  |
| pedal_17_0.25_level_0.75 | 220Hz −60→−3 | compression_db | -23.53 | -23.87 | -0.33 | info |  |
| pedal_17_0.25_level_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.25_level_1 | L | level_delta_db | -20.41 | -20.32 | 0.09 | info |  |
| pedal_17_0.25_level_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.53 | 1.53 | info |  |
| pedal_17_0.25_level_1 | S3 | thd_delta_median_db | 0.00 | -0.37 | -0.37 | info |  |
| pedal_17_0.25_level_1 | 220Hz −60→−3 | compression_db | -23.53 | -23.87 | -0.33 | info |  |
| pedal_17_0.75_level_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.75_level_0 | L | level_delta_db | -240.00 | -240.00 | 0.00 | info |  |
| pedal_17_0.75_level_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | — | — | info |  |
| pedal_17_0.75_level_0 | 220Hz −60→−3 | compression_db | -57.00 | -57.00 | 0.00 | info |  |
| pedal_17_0.75_level_0 | S3 | level0_silence_dbfs | -240.00 | -240.00 | 0.00 | ≤-100 | pass |
| pedal_17_0.75_level_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.75_level_0.25 | L | level_delta_db | -32.36 | -32.27 | 0.09 | info |  |
| pedal_17_0.75_level_0.25 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.46 | 1.46 | info |  |
| pedal_17_0.75_level_0.25 | S3 | thd_delta_median_db | 0.00 | -0.09 | -0.09 | info |  |
| pedal_17_0.75_level_0.25 | 220Hz −60→−3 | compression_db | -31.15 | -30.86 | 0.28 | info |  |
| pedal_17_0.75_level_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.75_level_0.5 | L | level_delta_db | -26.35 | -26.25 | 0.10 | info |  |
| pedal_17_0.75_level_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.46 | 1.46 | info |  |
| pedal_17_0.75_level_0.5 | S3 | thd_delta_median_db | 0.00 | -0.09 | -0.09 | info |  |
| pedal_17_0.75_level_0.5 | 220Hz −60→−3 | compression_db | -31.15 | -30.86 | 0.28 | info |  |
| pedal_17_0.75_level_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.75_level_0.75 | L | level_delta_db | -22.83 | -22.73 | 0.10 | info |  |
| pedal_17_0.75_level_0.75 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.46 | 1.46 | info |  |
| pedal_17_0.75_level_0.75 | S3 | thd_delta_median_db | 0.00 | -0.09 | -0.09 | info |  |
| pedal_17_0.75_level_0.75 | 220Hz −60→−3 | compression_db | -31.15 | -30.86 | 0.28 | info |  |
| pedal_17_0.75_level_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.75_level_1 | L | level_delta_db | -20.33 | -20.23 | 0.10 | info |  |
| pedal_17_0.75_level_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.46 | 1.46 | info |  |
| pedal_17_0.75_level_1 | S3 | thd_delta_median_db | 0.00 | -0.09 | -0.09 | info |  |
| pedal_17_0.75_level_1 | 220Hz −60→−3 | compression_db | -31.15 | -30.86 | 0.28 | info |  |
| od_mid_A01 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| od_mid_A01 | L | level_delta_db | -36.48 | -35.97 | 0.51 | info |  |
| od_mid_A02 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| od_mid_A02 | L | level_delta_db | -31.14 | -31.38 | -0.24 | info |  |
| od_mid_A03 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| od_mid_A03 | L | level_delta_db | -29.47 | -29.87 | -0.40 | info |  |
| od_mid_A04 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| od_mid_A04 | L | level_delta_db | -33.13 | -32.02 | 1.11 | info |  |
| od_mid_A05 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| od_mid_A05 | L | level_delta_db | -36.30 | -36.02 | 0.27 | info |  |
| od_mid_A06 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| od_mid_A06 | L | level_delta_db | -29.70 | -30.12 | -0.42 | info |  |
| od_alloc_check | processBlock | alloc_new_calls | 0.00 | 0.00 | 0.00 | ≤0 | pass |

## Непройденные точки (0)

Нет.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
