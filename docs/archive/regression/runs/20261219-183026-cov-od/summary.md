# Регрессия OD — cov-od

Запуск 20261219-183026, backend `plugin`, бинарник `build/buzzrig_render` (SHA-256 `46141715481d249b…`).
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
| plugin | tone_direction_db | 15.99 | 16.08 | 0.09 | знак как у эталона, |cand|≥1 | pass |
| plugin | tone_direction_db | 15.44 | 15.26 | -0.18 | знак как у эталона, |cand|≥1 | pass |
| plugin | tone_direction_db | 15.33 | 15.16 | -0.17 | знак как у эталона, |cand|≥1 | pass |
| plugin | even_h2_max_dbc | -17.54 | -30.54 | -13.01 | ≥-50 | pass |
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
| * | drive 0 | tone_direction_db | 15.99 | 16.08 | 0.09 | знак как у эталона, |cand|≥1 | pass |
| * | drive 0.5 | tone_direction_db | 15.44 | 15.26 | -0.18 | знак как у эталона, |cand|≥1 | pass |
| * | drive 1 | tone_direction_db | 15.33 | 15.16 | -0.17 | знак как у эталона, |cand|≥1 | pass |
| * | S3 220/1000 Hz | even_h2_max_dbc | -17.54 | -30.54 | -13.01 | ≥-50 | pass |
| * | * | failed_points | 0.00 | 0.00 | 0.00 | 0 из 44 | pass |

## Кейсы OD

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| pedal_17_0_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_0 | L | level_delta_db | -28.88 | -27.32 | 1.56 | info |  |
| pedal_17_0_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.37 | 1.37 | info |  |
| pedal_17_0_0 | S3 | thd_delta_median_db | 0.00 | -0.19 | -0.19 | info |  |
| pedal_17_0_0 | 220Hz −60→−3 | compression_db | -6.82 | -7.25 | -0.43 | info |  |
| pedal_17_0_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_0.5 | L | level_delta_db | -26.88 | -26.30 | 0.58 | info |  |
| pedal_17_0_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.39 | 1.39 | info |  |
| pedal_17_0_0.5 | S3 | thd_delta_median_db | 0.00 | 1.84 | 1.84 | info |  |
| pedal_17_0_0.5 | 220Hz −60→−3 | compression_db | -6.81 | -7.25 | -0.44 | info |  |
| pedal_17_0_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_1 | L | level_delta_db | -23.06 | -25.97 | -2.91 | info |  |
| pedal_17_0_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 2.78 | 2.78 | info |  |
| pedal_17_0_1 | S3 | thd_delta_median_db | 0.00 | 1.79 | 1.79 | info |  |
| pedal_17_0_1 | 220Hz −60→−3 | compression_db | -6.77 | -7.24 | -0.48 | info |  |
| pedal_17_0_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_S4_-18 | L | level_delta_db | -30.96 | -29.47 | 1.49 | info |  |
| pedal_17_0_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0_S5 | L | level_delta_db | -26.88 | -26.89 | -0.01 | info |  |
| pedal_17_0_S5 | S5 | imd_abs_delta_median_db | 0.00 | 4.30 | 4.30 | info |  |
| pedal_17_0.5_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_0 | L | level_delta_db | -28.27 | -26.69 | 1.58 | info |  |
| pedal_17_0.5_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 2.23 | 2.23 | info |  |
| pedal_17_0.5_0 | S3 | thd_delta_median_db | 0.00 | -1.30 | -1.30 | info |  |
| pedal_17_0.5_0 | 220Hz −60→−3 | compression_db | -28.52 | -27.37 | 1.15 | info |  |
| pedal_17_0.5_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_0.5 | L | level_delta_db | -26.38 | -25.71 | 0.67 | info |  |
| pedal_17_0.5_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.77 | 1.77 | info |  |
| pedal_17_0.5_0.5 | S3 | thd_delta_median_db | 0.00 | -0.62 | -0.62 | info |  |
| pedal_17_0.5_0.5 | 220Hz −60→−3 | compression_db | -28.50 | -27.35 | 1.15 | info |  |
| pedal_17_0.5_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_1 | L | level_delta_db | -22.71 | -25.39 | -2.69 | info |  |
| pedal_17_0.5_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 2.08 | 2.08 | info |  |
| pedal_17_0.5_1 | S3 | thd_delta_median_db | 0.00 | -0.68 | -0.68 | info |  |
| pedal_17_0.5_1 | 220Hz −60→−3 | compression_db | -28.45 | -27.35 | 1.10 | info |  |
| pedal_17_0.5_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_S4_-18 | L | level_delta_db | -29.67 | -28.01 | 1.66 | info |  |
| pedal_17_0.5_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.5_S5 | L | level_delta_db | -25.90 | -25.63 | 0.28 | info |  |
| pedal_17_0.5_S5 | S5 | imd_abs_delta_median_db | 0.00 | 5.02 | 5.02 | info |  |
| pedal_17_1_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_1_0 | L | level_delta_db | -28.22 | -26.61 | 1.61 | info |  |
| pedal_17_1_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 2.20 | 2.20 | info |  |
| pedal_17_1_0 | S3 | thd_delta_median_db | 0.00 | -0.92 | -0.92 | info |  |
| pedal_17_1_0 | 220Hz −60→−3 | compression_db | -32.79 | -31.95 | 0.84 | info |  |
| pedal_17_1_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_1_0.5 | L | level_delta_db | -26.34 | -25.63 | 0.70 | info |  |
| pedal_17_1_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.88 | 1.88 | info |  |
| pedal_17_1_0.5 | S3 | thd_delta_median_db | 0.00 | 1.04 | 1.04 | info |  |
| pedal_17_1_0.5 | 220Hz −60→−3 | compression_db | -32.78 | -31.93 | 0.85 | info |  |
| pedal_17_1_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_1_1 | L | level_delta_db | -22.68 | -25.32 | -2.64 | info |  |
| pedal_17_1_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.99 | 1.99 | info |  |
| pedal_17_1_1 | S3 | thd_delta_median_db | 0.00 | -0.47 | -0.47 | info |  |
| pedal_17_1_1 | 220Hz −60→−3 | compression_db | -32.75 | -31.93 | 0.82 | info |  |
| pedal_17_1_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_1_S4_-18 | L | level_delta_db | -29.60 | -27.93 | 1.67 | info |  |
| pedal_17_1_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_1_S5 | L | level_delta_db | -25.86 | -25.55 | 0.32 | info |  |
| pedal_17_1_S5 | S5 | imd_abs_delta_median_db | 0.00 | 4.53 | 4.53 | info |  |
| pedal_17_0.25_level_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.25_level_0 | L | level_delta_db | -240.00 | -240.00 | 0.00 | info |  |
| pedal_17_0.25_level_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | — | — | info |  |
| pedal_17_0.25_level_0 | 220Hz −60→−3 | compression_db | -57.00 | -57.00 | 0.00 | info |  |
| pedal_17_0.25_level_0 | S3 | level0_silence_dbfs | -240.00 | -240.00 | 0.00 | ≤-100 | pass |
| pedal_17_0.25_level_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.25_level_0.25 | L | level_delta_db | -32.45 | -31.81 | 0.63 | info |  |
| pedal_17_0.25_level_0.25 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.75 | 1.75 | info |  |
| pedal_17_0.25_level_0.25 | S3 | thd_delta_median_db | 0.00 | -0.93 | -0.93 | info |  |
| pedal_17_0.25_level_0.25 | 220Hz −60→−3 | compression_db | -23.53 | -22.96 | 0.57 | info |  |
| pedal_17_0.25_level_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.25_level_0.5 | L | level_delta_db | -26.44 | -25.79 | 0.64 | info |  |
| pedal_17_0.25_level_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.74 | 1.74 | info |  |
| pedal_17_0.25_level_0.5 | S3 | thd_delta_median_db | 0.00 | -0.93 | -0.93 | info |  |
| pedal_17_0.25_level_0.5 | 220Hz −60→−3 | compression_db | -23.53 | -22.96 | 0.57 | info |  |
| pedal_17_0.25_level_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.25_level_0.75 | L | level_delta_db | -22.92 | -22.27 | 0.65 | info |  |
| pedal_17_0.25_level_0.75 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.73 | 1.73 | info |  |
| pedal_17_0.25_level_0.75 | S3 | thd_delta_median_db | 0.00 | -0.93 | -0.93 | info |  |
| pedal_17_0.25_level_0.75 | 220Hz −60→−3 | compression_db | -23.53 | -22.96 | 0.57 | info |  |
| pedal_17_0.25_level_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.25_level_1 | L | level_delta_db | -20.41 | -19.77 | 0.64 | info |  |
| pedal_17_0.25_level_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.74 | 1.74 | info |  |
| pedal_17_0.25_level_1 | S3 | thd_delta_median_db | 0.00 | -0.93 | -0.93 | info |  |
| pedal_17_0.25_level_1 | 220Hz −60→−3 | compression_db | -23.53 | -22.96 | 0.57 | info |  |
| pedal_17_0.75_level_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.75_level_0 | L | level_delta_db | -240.00 | -240.00 | 0.00 | info |  |
| pedal_17_0.75_level_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | — | — | info |  |
| pedal_17_0.75_level_0 | 220Hz −60→−3 | compression_db | -57.00 | -57.00 | 0.00 | info |  |
| pedal_17_0.75_level_0 | S3 | level0_silence_dbfs | -240.00 | -240.00 | 0.00 | ≤-100 | pass |
| pedal_17_0.75_level_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.75_level_0.25 | L | level_delta_db | -32.36 | -31.68 | 0.68 | info |  |
| pedal_17_0.75_level_0.25 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.86 | 1.86 | info |  |
| pedal_17_0.75_level_0.25 | S3 | thd_delta_median_db | 0.00 | 0.59 | 0.59 | info |  |
| pedal_17_0.75_level_0.25 | 220Hz −60→−3 | compression_db | -31.15 | -30.02 | 1.13 | info |  |
| pedal_17_0.75_level_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.75_level_0.5 | L | level_delta_db | -26.35 | -25.66 | 0.69 | info |  |
| pedal_17_0.75_level_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.86 | 1.86 | info |  |
| pedal_17_0.75_level_0.5 | S3 | thd_delta_median_db | 0.00 | 0.59 | 0.59 | info |  |
| pedal_17_0.75_level_0.5 | 220Hz −60→−3 | compression_db | -31.15 | -30.02 | 1.13 | info |  |
| pedal_17_0.75_level_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.75_level_0.75 | L | level_delta_db | -22.83 | -22.14 | 0.69 | info |  |
| pedal_17_0.75_level_0.75 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.86 | 1.86 | info |  |
| pedal_17_0.75_level_0.75 | S3 | thd_delta_median_db | 0.00 | 0.59 | 0.59 | info |  |
| pedal_17_0.75_level_0.75 | 220Hz −60→−3 | compression_db | -31.15 | -30.02 | 1.13 | info |  |
| pedal_17_0.75_level_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_17_0.75_level_1 | L | level_delta_db | -20.33 | -19.64 | 0.69 | info |  |
| pedal_17_0.75_level_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.86 | 1.86 | info |  |
| pedal_17_0.75_level_1 | S3 | thd_delta_median_db | 0.00 | 0.59 | 0.59 | info |  |
| pedal_17_0.75_level_1 | 220Hz −60→−3 | compression_db | -31.15 | -30.02 | 1.13 | info |  |
| od_mid_A01 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| od_mid_A01 | L | level_delta_db | -36.48 | -34.40 | 2.08 | info |  |
| od_mid_A02 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| od_mid_A02 | L | level_delta_db | -31.14 | -30.04 | 1.10 | info |  |
| od_mid_A03 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| od_mid_A03 | L | level_delta_db | -29.47 | -28.38 | 1.09 | info |  |
| od_mid_A04 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| od_mid_A04 | L | level_delta_db | -33.13 | -30.64 | 2.50 | info |  |
| od_mid_A05 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| od_mid_A05 | L | level_delta_db | -36.30 | -34.86 | 1.43 | info |  |
| od_mid_A06 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| od_mid_A06 | L | level_delta_db | -29.70 | -28.65 | 1.05 | info |  |
| od_alloc_check | processBlock | alloc_new_calls | 0.00 | 0.00 | 0.00 | ≤0 | pass |

## Непройденные точки (0)

Нет.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
