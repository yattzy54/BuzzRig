# Регрессия DRT — cov-drt

Запуск 20261219-183032, backend `plugin`, бинарник `build/buzzrig_render` (SHA-256 `46141715481d249b…`).
Кейсов: 32 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | level_law_db | 15.39 | 15.29 | -0.10 | |Δ|≤0.5 | pass |
| plugin | level_law_db | 24.39 | 24.24 | -0.15 | |Δ|≤0.5 | pass |
| plugin | level_law_db | 30.78 | 30.58 | -0.20 | |Δ|≤0.5 | pass |
| plugin | level_law_db | 15.39 | 15.29 | -0.10 | |Δ|≤0.5 | pass |
| plugin | level_law_db | 24.39 | 24.24 | -0.15 | |Δ|≤0.5 | pass |
| plugin | level_law_db | 30.78 | 30.58 | -0.20 | |Δ|≤0.5 | pass |
| plugin | tone_direction_db | -17.60 | -21.41 | -3.80 | знак как у эталона, |cand|≥1 | pass |
| plugin | tone_direction_db | -17.72 | -21.44 | -3.73 | знак как у эталона, |cand|≥1 | pass |
| plugin | tone_direction_db | -17.40 | -21.25 | -3.84 | знак как у эталона, |cand|≥1 | pass |
| plugin | even_h2_max_dbc | -21.80 | -94.56 | -72.75 | ≤-90 | pass |
| plugin | failed_points | 0.00 | 0.00 | 0.00 | 0 из 44 | pass |

## Агрегаты DRT по точкам

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| * | drive 0.25, level 0.5 | level_law_db | 15.39 | 15.29 | -0.10 | |Δ|≤0.5 | pass |
| * | drive 0.25, level 0.75 | level_law_db | 24.39 | 24.24 | -0.15 | |Δ|≤0.5 | pass |
| * | drive 0.25, level 1 | level_law_db | 30.78 | 30.58 | -0.20 | |Δ|≤0.5 | pass |
| * | drive 0.75, level 0.5 | level_law_db | 15.39 | 15.29 | -0.10 | |Δ|≤0.5 | pass |
| * | drive 0.75, level 0.75 | level_law_db | 24.39 | 24.24 | -0.15 | |Δ|≤0.5 | pass |
| * | drive 0.75, level 1 | level_law_db | 30.78 | 30.58 | -0.20 | |Δ|≤0.5 | pass |
| * | drive 0 | tone_direction_db | -17.60 | -21.41 | -3.80 | знак как у эталона, |cand|≥1 | pass |
| * | drive 0.5 | tone_direction_db | -17.72 | -21.44 | -3.73 | знак как у эталона, |cand|≥1 | pass |
| * | drive 1 | tone_direction_db | -17.40 | -21.25 | -3.84 | знак как у эталона, |cand|≥1 | pass |
| * | S3 220/1000 Hz | even_h2_max_dbc | -21.80 | -94.56 | -72.75 | ≤-90 | pass |
| * | * | failed_points | 0.00 | 0.00 | 0.00 | 0 из 44 | pass |

## Кейсы DRT

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| pedal_21_0_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_0 | L | level_delta_db | -39.51 | -40.25 | -0.74 | info |  |
| pedal_21_0_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.77 | 0.77 | info |  |
| pedal_21_0_0 | S3 | thd_delta_median_db | 0.00 | -2.77 | -2.77 | info |  |
| pedal_21_0_0 | 220Hz −60→−3 | compression_db | -10.84 | -10.57 | 0.27 | info |  |
| pedal_21_0_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_0.5 | L | level_delta_db | -40.32 | -41.05 | -0.73 | info |  |
| pedal_21_0_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.63 | 1.63 | info |  |
| pedal_21_0_0.5 | S3 | thd_delta_median_db | 0.00 | -3.65 | -3.65 | info |  |
| pedal_21_0_0.5 | 220Hz −60→−3 | compression_db | -10.89 | -10.56 | 0.33 | info |  |
| pedal_21_0_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_1 | L | level_delta_db | -41.84 | -41.89 | -0.06 | info |  |
| pedal_21_0_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 4.54 | 4.54 | info |  |
| pedal_21_0_1 | S3 | thd_delta_median_db | 0.00 | -6.24 | -6.24 | info |  |
| pedal_21_0_1 | 220Hz −60→−3 | compression_db | -11.11 | -10.59 | 0.52 | info |  |
| pedal_21_0_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_S4_-18 | L | level_delta_db | -40.88 | -42.09 | -1.21 | info |  |
| pedal_21_0_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_S5 | L | level_delta_db | -38.98 | -39.64 | -0.66 | info |  |
| pedal_21_0_S5 | S5 | imd_abs_delta_median_db | 0.00 | 7.09 | 7.09 | info |  |
| pedal_21_0.5_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_0 | L | level_delta_db | -35.16 | -35.36 | -0.20 | info |  |
| pedal_21_0.5_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.05 | 0.05 | info |  |
| pedal_21_0.5_0 | S3 | thd_delta_median_db | 0.00 | -0.32 | -0.32 | info |  |
| pedal_21_0.5_0 | 220Hz −60→−3 | compression_db | -44.41 | -44.16 | 0.25 | info |  |
| pedal_21_0.5_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_0.5 | L | level_delta_db | -36.12 | -36.00 | 0.12 | info |  |
| pedal_21_0.5_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.76 | 0.76 | info |  |
| pedal_21_0.5_0.5 | S3 | thd_delta_median_db | 0.00 | -0.15 | -0.15 | info |  |
| pedal_21_0.5_0.5 | 220Hz −60→−3 | compression_db | -44.60 | -44.22 | 0.38 | info |  |
| pedal_21_0.5_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_1 | L | level_delta_db | -37.90 | -36.67 | 1.23 | info |  |
| pedal_21_0.5_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.40 | 1.40 | info |  |
| pedal_21_0.5_1 | S3 | thd_delta_median_db | 0.00 | -0.98 | -0.98 | info |  |
| pedal_21_0.5_1 | 220Hz −60→−3 | compression_db | -45.04 | -44.42 | 0.62 | info |  |
| pedal_21_0.5_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_S4_-18 | L | level_delta_db | -35.36 | -35.00 | 0.36 | info |  |
| pedal_21_0.5_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_S5 | L | level_delta_db | -33.75 | -33.34 | 0.41 | info |  |
| pedal_21_0.5_S5 | S5 | imd_abs_delta_median_db | 0.00 | 8.83 | 8.83 | info |  |
| pedal_21_1_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_0 | L | level_delta_db | -34.65 | -34.51 | 0.14 | info |  |
| pedal_21_1_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.05 | 0.05 | info |  |
| pedal_21_1_0 | S3 | thd_delta_median_db | 0.00 | -0.02 | -0.02 | info |  |
| pedal_21_1_0 | 220Hz −60→−3 | compression_db | -55.48 | -56.27 | -0.78 | info |  |
| pedal_21_1_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_0.5 | L | level_delta_db | -35.41 | -35.13 | 0.28 | info |  |
| pedal_21_1_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.31 | 0.31 | info |  |
| pedal_21_1_0.5 | S3 | thd_delta_median_db | 0.00 | 0.15 | 0.15 | info |  |
| pedal_21_1_0.5 | 220Hz −60→−3 | compression_db | -55.64 | -56.33 | -0.70 | info |  |
| pedal_21_1_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_1 | L | level_delta_db | -36.87 | -35.78 | 1.08 | info |  |
| pedal_21_1_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.29 | 1.29 | info |  |
| pedal_21_1_1 | S3 | thd_delta_median_db | 0.00 | 0.85 | 0.85 | info |  |
| pedal_21_1_1 | 220Hz −60→−3 | compression_db | -55.92 | -56.51 | -0.59 | info |  |
| pedal_21_1_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_S4_-18 | L | level_delta_db | -35.51 | -34.69 | 0.83 | info |  |
| pedal_21_1_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_S5 | L | level_delta_db | -33.59 | -33.19 | 0.40 | info |  |
| pedal_21_1_S5 | S5 | imd_abs_delta_median_db | 0.00 | 9.19 | 9.19 | info |  |
| pedal_21_0.25_level_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_0 | L | level_delta_db | -240.00 | -240.00 | 0.00 | info |  |
| pedal_21_0.25_level_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | — | — | info |  |
| pedal_21_0.25_level_0 | 220Hz −60→−3 | compression_db | -57.00 | -57.00 | 0.00 | info |  |
| pedal_21_0.25_level_0 | S3 | level0_silence_dbfs | -240.00 | -240.00 | 0.00 | ≤-100 | pass |
| pedal_21_0.25_level_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_0.25 | L | level_delta_db | -52.65 | -52.78 | -0.13 | info |  |
| pedal_21_0.25_level_0.25 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.93 | 0.93 | info |  |
| pedal_21_0.25_level_0.25 | S3 | thd_delta_median_db | 0.00 | -2.16 | -2.16 | info |  |
| pedal_21_0.25_level_0.25 | 220Hz −60→−3 | compression_db | -27.43 | -27.28 | 0.15 | info |  |
| pedal_21_0.25_level_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_0.5 | L | level_delta_db | -37.26 | -37.49 | -0.23 | info |  |
| pedal_21_0.25_level_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.84 | 0.84 | info |  |
| pedal_21_0.25_level_0.5 | S3 | thd_delta_median_db | 0.00 | -1.75 | -1.75 | info |  |
| pedal_21_0.25_level_0.5 | 220Hz −60→−3 | compression_db | -27.43 | -27.28 | 0.15 | info |  |
| pedal_21_0.25_level_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_0.75 | L | level_delta_db | -28.26 | -28.54 | -0.28 | info |  |
| pedal_21_0.25_level_0.75 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.80 | 0.80 | info |  |
| pedal_21_0.25_level_0.75 | S3 | thd_delta_median_db | 0.00 | -1.75 | -1.75 | info |  |
| pedal_21_0.25_level_0.75 | 220Hz −60→−3 | compression_db | -27.43 | -27.28 | 0.15 | info |  |
| pedal_21_0.25_level_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_1 | L | level_delta_db | -21.87 | -22.19 | -0.32 | info |  |
| pedal_21_0.25_level_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.80 | 0.80 | info |  |
| pedal_21_0.25_level_1 | S3 | thd_delta_median_db | 0.00 | -1.75 | -1.75 | info |  |
| pedal_21_0.25_level_1 | 220Hz −60→−3 | compression_db | -27.43 | -27.28 | 0.15 | info |  |
| pedal_21_0.75_level_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_0 | L | level_delta_db | -240.00 | -240.00 | 0.00 | info |  |
| pedal_21_0.75_level_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | — | — | info |  |
| pedal_21_0.75_level_0 | 220Hz −60→−3 | compression_db | -57.00 | -57.00 | 0.00 | info |  |
| pedal_21_0.75_level_0 | S3 | level0_silence_dbfs | -240.00 | -240.00 | 0.00 | ≤-100 | pass |
| pedal_21_0.75_level_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_0.25 | L | level_delta_db | -51.04 | -50.59 | 0.46 | info |  |
| pedal_21_0.75_level_0.25 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.85 | 0.85 | info |  |
| pedal_21_0.75_level_0.25 | S3 | thd_delta_median_db | 0.00 | 0.12 | 0.12 | info |  |
| pedal_21_0.75_level_0.25 | 220Hz −60→−3 | compression_db | -53.46 | -55.09 | -1.63 | info |  |
| pedal_21_0.75_level_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_0.5 | L | level_delta_db | -35.65 | -35.30 | 0.36 | info |  |
| pedal_21_0.75_level_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.76 | 0.76 | info |  |
| pedal_21_0.75_level_0.5 | S3 | thd_delta_median_db | 0.00 | 0.12 | 0.12 | info |  |
| pedal_21_0.75_level_0.5 | 220Hz −60→−3 | compression_db | -53.46 | -55.09 | -1.63 | info |  |
| pedal_21_0.75_level_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_0.75 | L | level_delta_db | -26.65 | -26.35 | 0.30 | info |  |
| pedal_21_0.75_level_0.75 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.70 | 0.70 | info |  |
| pedal_21_0.75_level_0.75 | S3 | thd_delta_median_db | 0.00 | 0.12 | 0.12 | info |  |
| pedal_21_0.75_level_0.75 | 220Hz −60→−3 | compression_db | -53.46 | -55.09 | -1.63 | info |  |
| pedal_21_0.75_level_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_1 | L | level_delta_db | -20.26 | -20.00 | 0.26 | info |  |
| pedal_21_0.75_level_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.66 | 0.66 | info |  |
| pedal_21_0.75_level_1 | S3 | thd_delta_median_db | 0.00 | 0.12 | 0.12 | info |  |
| pedal_21_0.75_level_1 | 220Hz −60→−3 | compression_db | -53.46 | -55.09 | -1.63 | info |  |
| drt_mid_A01 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A01 | L | level_delta_db | -39.93 | -39.25 | 0.68 | info |  |
| drt_mid_A02 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A02 | L | level_delta_db | -34.67 | -34.22 | 0.45 | info |  |
| drt_mid_A03 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A03 | L | level_delta_db | -33.28 | -32.96 | 0.32 | info |  |
| drt_mid_A04 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A04 | L | level_delta_db | -35.25 | -34.86 | 0.39 | info |  |
| drt_mid_A05 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A05 | L | level_delta_db | -37.96 | -38.24 | -0.28 | info |  |
| drt_mid_A06 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A06 | L | level_delta_db | -34.23 | -33.78 | 0.45 | info |  |
| drt_alloc_check | processBlock | alloc_new_calls | 0.00 | 0.00 | 0.00 | ≤0 | pass |

## Непройденные точки (0)

Нет.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
