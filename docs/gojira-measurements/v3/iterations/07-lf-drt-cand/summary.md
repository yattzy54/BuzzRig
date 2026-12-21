# Регрессия DRT — lf-drt-cand

Запуск 20261221-114109, backend `plugin`, бинарник `build/buzzrig_render` (SHA-256 `b3810b61a2b73ef8…`).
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
| plugin | tone_direction_db | -17.60 | -17.71 | -0.10 | знак как у эталона, |cand|≥1 | pass |
| plugin | tone_direction_db | -17.72 | -17.80 | -0.08 | знак как у эталона, |cand|≥1 | pass |
| plugin | tone_direction_db | -17.40 | -17.52 | -0.12 | знак как у эталона, |cand|≥1 | pass |
| plugin | even_h2_max_dbc | -21.80 | -115.64 | -93.83 | ≤-90 | pass |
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
| * | drive 0 | tone_direction_db | -17.60 | -17.71 | -0.10 | знак как у эталона, |cand|≥1 | pass |
| * | drive 0.5 | tone_direction_db | -17.72 | -17.80 | -0.08 | знак как у эталона, |cand|≥1 | pass |
| * | drive 1 | tone_direction_db | -17.40 | -17.52 | -0.12 | знак как у эталона, |cand|≥1 | pass |
| * | S3 220/1000 Hz | even_h2_max_dbc | -21.80 | -115.64 | -93.83 | ≤-90 | pass |
| * | * | failed_points | 0.00 | 0.00 | 0.00 | 0 из 44 | pass |

## Кейсы DRT

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| pedal_21_0_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_0 | L | level_delta_db | -39.51 | -39.04 | 0.47 | info |  |
| pedal_21_0_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.54 | 0.54 | info |  |
| pedal_21_0_0 | S3 | thd_delta_median_db | 0.00 | 0.20 | 0.20 | info |  |
| pedal_21_0_0 | 220Hz −60→−3 | compression_db | -10.84 | -11.16 | -0.32 | info |  |
| pedal_21_0_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_0.5 | L | level_delta_db | -40.32 | -39.86 | 0.46 | info |  |
| pedal_21_0_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | — | — | info |  |
| pedal_21_0_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_1 | L | level_delta_db | -41.84 | -41.39 | 0.44 | info |  |
| pedal_21_0_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.52 | 0.52 | info |  |
| pedal_21_0_1 | S3 | thd_delta_median_db | 0.00 | -0.22 | -0.22 | info |  |
| pedal_21_0_1 | 220Hz −60→−3 | compression_db | -11.11 | -11.44 | -0.33 | info |  |
| pedal_21_0_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_S4_-18 | L | level_delta_db | -40.88 | -40.65 | 0.23 | info |  |
| pedal_21_0_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_S5 | L | level_delta_db | -38.98 | -38.59 | 0.39 | info |  |
| pedal_21_0_S5 | S5 | imd_abs_delta_median_db | 0.00 | 0.97 | 0.97 | info |  |
| pedal_21_0.5_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_0 | L | level_delta_db | -35.16 | -35.05 | 0.11 | info |  |
| pedal_21_0.5_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.09 | 0.09 | info |  |
| pedal_21_0.5_0 | S3 | thd_delta_median_db | 0.00 | -0.05 | -0.05 | info |  |
| pedal_21_0.5_0 | 220Hz −60→−3 | compression_db | -44.41 | -44.76 | -0.35 | info |  |
| pedal_21_0.5_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_0.5 | L | level_delta_db | -36.12 | -36.04 | 0.08 | info |  |
| pedal_21_0.5_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.08 | 0.08 | info |  |
| pedal_21_0.5_0.5 | S3 | thd_delta_median_db | 0.00 | -0.07 | -0.07 | info |  |
| pedal_21_0.5_0.5 | 220Hz −60→−3 | compression_db | -44.60 | -44.94 | -0.34 | info |  |
| pedal_21_0.5_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_1 | L | level_delta_db | -37.90 | -37.79 | 0.11 | info |  |
| pedal_21_0.5_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.11 | 0.11 | info |  |
| pedal_21_0.5_1 | S3 | thd_delta_median_db | 0.00 | -0.13 | -0.13 | info |  |
| pedal_21_0.5_1 | 220Hz −60→−3 | compression_db | -45.04 | -45.40 | -0.36 | info |  |
| pedal_21_0.5_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_S4_-18 | L | level_delta_db | -35.36 | -35.13 | 0.22 | info |  |
| pedal_21_0.5_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_S5 | L | level_delta_db | -33.75 | -33.65 | 0.10 | info |  |
| pedal_21_0.5_S5 | S5 | imd_abs_delta_median_db | 0.00 | 4.22 | 4.22 | info |  |
| pedal_21_1_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_0 | L | level_delta_db | -34.65 | -34.43 | 0.22 | info |  |
| pedal_21_1_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.06 | 0.06 | info |  |
| pedal_21_1_0 | S3 | thd_delta_median_db | 0.00 | -0.02 | -0.02 | info |  |
| pedal_21_1_0 | 220Hz −60→−3 | compression_db | -55.48 | -55.99 | -0.50 | info |  |
| pedal_21_1_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_0.5 | L | level_delta_db | -35.41 | -35.37 | 0.03 | info |  |
| pedal_21_1_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.06 | 0.06 | info |  |
| pedal_21_1_0.5 | S3 | thd_delta_median_db | 0.00 | -0.02 | -0.02 | info |  |
| pedal_21_1_0.5 | 220Hz −60→−3 | compression_db | -55.64 | -56.15 | -0.51 | info |  |
| pedal_21_1_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_1 | L | level_delta_db | -36.87 | -37.06 | -0.19 | info |  |
| pedal_21_1_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.11 | 0.11 | info |  |
| pedal_21_1_1 | S3 | thd_delta_median_db | 0.00 | -0.07 | -0.07 | info |  |
| pedal_21_1_1 | 220Hz −60→−3 | compression_db | -55.92 | -56.45 | -0.53 | info |  |
| pedal_21_1_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_S4_-18 | L | level_delta_db | -35.51 | -35.07 | 0.44 | info |  |
| pedal_21_1_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_S5 | L | level_delta_db | -33.59 | -33.54 | 0.05 | info |  |
| pedal_21_1_S5 | S5 | imd_abs_delta_median_db | 0.00 | 4.64 | 4.64 | info |  |
| pedal_21_0.25_level_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_0 | L | level_delta_db | -240.00 | -240.00 | 0.00 | info |  |
| pedal_21_0.25_level_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | — | — | info |  |
| pedal_21_0.25_level_0 | 220Hz −60→−3 | compression_db | -57.00 | -57.00 | 0.00 | info |  |
| pedal_21_0.25_level_0 | S3 | level0_silence_dbfs | -240.00 | -240.00 | 0.00 | ≤-100 | pass |
| pedal_21_0.25_level_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_0.25 | L | level_delta_db | -52.65 | -52.53 | 0.12 | info |  |
| pedal_21_0.25_level_0.25 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.20 | 0.20 | info |  |
| pedal_21_0.25_level_0.25 | S3 | thd_delta_median_db | 0.00 | -0.24 | -0.24 | info |  |
| pedal_21_0.25_level_0.25 | 220Hz −60→−3 | compression_db | -27.43 | -28.02 | -0.60 | info |  |
| pedal_21_0.25_level_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_0.5 | L | level_delta_db | -37.26 | -37.24 | 0.02 | info |  |
| pedal_21_0.25_level_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.14 | 0.14 | info |  |
| pedal_21_0.25_level_0.5 | S3 | thd_delta_median_db | 0.00 | -0.24 | -0.24 | info |  |
| pedal_21_0.25_level_0.5 | 220Hz −60→−3 | compression_db | -27.43 | -28.02 | -0.60 | info |  |
| pedal_21_0.25_level_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_0.75 | L | level_delta_db | -28.26 | -28.29 | -0.04 | info |  |
| pedal_21_0.25_level_0.75 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.14 | 0.14 | info |  |
| pedal_21_0.25_level_0.75 | S3 | thd_delta_median_db | 0.00 | -0.24 | -0.24 | info |  |
| pedal_21_0.25_level_0.75 | 220Hz −60→−3 | compression_db | -27.43 | -28.02 | -0.60 | info |  |
| pedal_21_0.25_level_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_1 | L | level_delta_db | -21.87 | -21.95 | -0.08 | info |  |
| pedal_21_0.25_level_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.13 | 0.13 | info |  |
| pedal_21_0.25_level_1 | S3 | thd_delta_median_db | 0.00 | -0.24 | -0.24 | info |  |
| pedal_21_0.25_level_1 | 220Hz −60→−3 | compression_db | -27.43 | -28.02 | -0.60 | info |  |
| pedal_21_0.75_level_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_0 | L | level_delta_db | -240.00 | -240.00 | 0.00 | info |  |
| pedal_21_0.75_level_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | — | — | info |  |
| pedal_21_0.75_level_0 | 220Hz −60→−3 | compression_db | -57.00 | -57.00 | 0.00 | info |  |
| pedal_21_0.75_level_0 | S3 | level0_silence_dbfs | -240.00 | -240.00 | 0.00 | ≤-100 | pass |
| pedal_21_0.75_level_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_0.25 | L | level_delta_db | -51.04 | -50.83 | 0.21 | info |  |
| pedal_21_0.75_level_0.25 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.16 | 0.16 | info |  |
| pedal_21_0.75_level_0.25 | S3 | thd_delta_median_db | 0.00 | -0.04 | -0.04 | info |  |
| pedal_21_0.75_level_0.25 | 220Hz −60→−3 | compression_db | -53.46 | -54.36 | -0.90 | info |  |
| pedal_21_0.75_level_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_0.5 | L | level_delta_db | -35.65 | -35.54 | 0.12 | info |  |
| pedal_21_0.75_level_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.06 | 0.06 | info |  |
| pedal_21_0.75_level_0.5 | S3 | thd_delta_median_db | 0.00 | -0.04 | -0.04 | info |  |
| pedal_21_0.75_level_0.5 | 220Hz −60→−3 | compression_db | -53.46 | -54.36 | -0.90 | info |  |
| pedal_21_0.75_level_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_0.75 | L | level_delta_db | -26.65 | -26.59 | 0.06 | info |  |
| pedal_21_0.75_level_0.75 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.05 | 0.05 | info |  |
| pedal_21_0.75_level_0.75 | S3 | thd_delta_median_db | 0.00 | -0.04 | -0.04 | info |  |
| pedal_21_0.75_level_0.75 | 220Hz −60→−3 | compression_db | -53.46 | -54.36 | -0.90 | info |  |
| pedal_21_0.75_level_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_1 | L | level_delta_db | -20.26 | -20.25 | 0.02 | info |  |
| pedal_21_0.75_level_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.09 | 0.09 | info |  |
| pedal_21_0.75_level_1 | S3 | thd_delta_median_db | 0.00 | -0.04 | -0.04 | info |  |
| pedal_21_0.75_level_1 | 220Hz −60→−3 | compression_db | -53.46 | -54.36 | -0.90 | info |  |
| drt_mid_A01 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A01 | L | level_delta_db | -39.93 | -40.05 | -0.12 | info |  |
| drt_mid_A02 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A02 | L | level_delta_db | -34.67 | -34.36 | 0.30 | info |  |
| drt_mid_A03 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A03 | L | level_delta_db | -33.28 | -33.18 | 0.10 | info |  |
| drt_mid_A04 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A04 | L | level_delta_db | -35.25 | -35.31 | -0.06 | info |  |
| drt_mid_A05 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A05 | L | level_delta_db | -37.96 | -38.00 | -0.05 | info |  |
| drt_mid_A06 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A06 | L | level_delta_db | -34.23 | -34.20 | 0.03 | info |  |
| drt_alloc_check | processBlock | alloc_new_calls | 0.00 | 0.00 | 0.00 | ≤0 | pass |

## Непройденные точки (0)

Нет.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
