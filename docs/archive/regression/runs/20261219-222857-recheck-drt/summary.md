# Регрессия DRT — recheck-drt

Запуск 20261219-222857, backend `plugin`, бинарник `build/buzzrig_render` (SHA-256 `9482cbe1b4a08b35…`).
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
| plugin | tone_direction_db | -17.60 | -21.40 | -3.80 | знак как у эталона, |cand|≥1 | pass |
| plugin | tone_direction_db | -17.72 | -21.44 | -3.72 | знак как у эталона, |cand|≥1 | pass |
| plugin | tone_direction_db | -17.40 | -21.25 | -3.85 | знак как у эталона, |cand|≥1 | pass |
| plugin | even_h2_max_dbc | -21.80 | -96.70 | -74.89 | ≤-90 | pass |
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
| * | drive 0 | tone_direction_db | -17.60 | -21.40 | -3.80 | знак как у эталона, |cand|≥1 | pass |
| * | drive 0.5 | tone_direction_db | -17.72 | -21.44 | -3.72 | знак как у эталона, |cand|≥1 | pass |
| * | drive 1 | tone_direction_db | -17.40 | -21.25 | -3.85 | знак как у эталона, |cand|≥1 | pass |
| * | S3 220/1000 Hz | even_h2_max_dbc | -21.80 | -96.70 | -74.89 | ≤-90 | pass |
| * | * | failed_points | 0.00 | 0.00 | 0.00 | 0 из 44 | pass |

## Кейсы DRT

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| pedal_21_0_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_0 | L | level_delta_db | -39.51 | -39.48 | 0.03 | info |  |
| pedal_21_0_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.61 | 0.61 | info |  |
| pedal_21_0_0 | S3 | thd_delta_median_db | 0.00 | -0.85 | -0.85 | info |  |
| pedal_21_0_0 | 220Hz −60→−3 | compression_db | -10.84 | -11.10 | -0.26 | info |  |
| pedal_21_0_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_0.5 | L | level_delta_db | -40.32 | -40.14 | 0.18 | info |  |
| pedal_21_0_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.25 | 1.25 | info |  |
| pedal_21_0_0.5 | S3 | thd_delta_median_db | 0.00 | -0.83 | -0.83 | info |  |
| pedal_21_0_0.5 | 220Hz −60→−3 | compression_db | -10.89 | -11.09 | -0.21 | info |  |
| pedal_21_0_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_1 | L | level_delta_db | -41.84 | -40.81 | 1.03 | info |  |
| pedal_21_0_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.69 | 1.69 | info |  |
| pedal_21_0_1 | S3 | thd_delta_median_db | 0.00 | -2.46 | -2.46 | info |  |
| pedal_21_0_1 | 220Hz −60→−3 | compression_db | -11.11 | -11.13 | -0.02 | info |  |
| pedal_21_0_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_S4_-18 | L | level_delta_db | -40.88 | -41.43 | -0.55 | info |  |
| pedal_21_0_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_S5 | L | level_delta_db | -38.98 | -38.65 | 0.33 | info |  |
| pedal_21_0_S5 | S5 | imd_abs_delta_median_db | 0.00 | 1.58 | 1.58 | info |  |
| pedal_21_0.5_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_0 | L | level_delta_db | -35.16 | -35.17 | -0.01 | info |  |
| pedal_21_0.5_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.06 | 0.06 | info |  |
| pedal_21_0.5_0 | S3 | thd_delta_median_db | 0.00 | -0.13 | -0.13 | info |  |
| pedal_21_0.5_0 | 220Hz −60→−3 | compression_db | -44.41 | -44.71 | -0.30 | info |  |
| pedal_21_0.5_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_0.5 | L | level_delta_db | -36.12 | -35.78 | 0.34 | info |  |
| pedal_21_0.5_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.40 | 0.40 | info |  |
| pedal_21_0.5_0.5 | S3 | thd_delta_median_db | 0.00 | 0.11 | 0.11 | info |  |
| pedal_21_0.5_0.5 | 220Hz −60→−3 | compression_db | -44.60 | -44.77 | -0.18 | info |  |
| pedal_21_0.5_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_1 | L | level_delta_db | -37.90 | -36.42 | 1.48 | info |  |
| pedal_21_0.5_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.30 | 1.30 | info |  |
| pedal_21_0.5_1 | S3 | thd_delta_median_db | 0.00 | 0.77 | 0.77 | info |  |
| pedal_21_0.5_1 | 220Hz −60→−3 | compression_db | -45.04 | -44.97 | 0.07 | info |  |
| pedal_21_0.5_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_S4_-18 | L | level_delta_db | -35.36 | -34.77 | 0.59 | info |  |
| pedal_21_0.5_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_S5 | L | level_delta_db | -33.75 | -33.31 | 0.44 | info |  |
| pedal_21_0.5_S5 | S5 | imd_abs_delta_median_db | 0.00 | 2.29 | 2.29 | info |  |
| pedal_21_1_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_0 | L | level_delta_db | -34.65 | -34.47 | 0.18 | info |  |
| pedal_21_1_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.06 | 0.06 | info |  |
| pedal_21_1_0 | S3 | thd_delta_median_db | 0.00 | -0.03 | -0.03 | info |  |
| pedal_21_1_0 | 220Hz −60→−3 | compression_db | -55.48 | -55.98 | -0.50 | info |  |
| pedal_21_1_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_0.5 | L | level_delta_db | -35.41 | -35.07 | 0.33 | info |  |
| pedal_21_1_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.31 | 0.31 | info |  |
| pedal_21_1_0.5 | S3 | thd_delta_median_db | 0.00 | 0.16 | 0.16 | info |  |
| pedal_21_1_0.5 | 220Hz −60→−3 | compression_db | -55.64 | -56.05 | -0.41 | info |  |
| pedal_21_1_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_1 | L | level_delta_db | -36.87 | -35.71 | 1.15 | info |  |
| pedal_21_1_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.29 | 1.29 | info |  |
| pedal_21_1_1 | S3 | thd_delta_median_db | 0.00 | 0.83 | 0.83 | info |  |
| pedal_21_1_1 | 220Hz −60→−3 | compression_db | -55.92 | -56.24 | -0.32 | info |  |
| pedal_21_1_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_S4_-18 | L | level_delta_db | -35.51 | -34.68 | 0.84 | info |  |
| pedal_21_1_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_S5 | L | level_delta_db | -33.59 | -33.18 | 0.40 | info |  |
| pedal_21_1_S5 | S5 | imd_abs_delta_median_db | 0.00 | 2.89 | 2.89 | info |  |
| pedal_21_0.25_level_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_0 | L | level_delta_db | -240.00 | -240.00 | 0.00 | info |  |
| pedal_21_0.25_level_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | — | — | info |  |
| pedal_21_0.25_level_0 | 220Hz −60→−3 | compression_db | -57.00 | -57.00 | 0.00 | info |  |
| pedal_21_0.25_level_0 | S3 | level0_silence_dbfs | -240.00 | -240.00 | 0.00 | ≤-100 | pass |
| pedal_21_0.25_level_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_0.25 | L | level_delta_db | -52.65 | -52.35 | 0.30 | info |  |
| pedal_21_0.25_level_0.25 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.70 | 0.70 | info |  |
| pedal_21_0.25_level_0.25 | S3 | thd_delta_median_db | 0.00 | -0.12 | -0.12 | info |  |
| pedal_21_0.25_level_0.25 | 220Hz −60→−3 | compression_db | -27.43 | -27.86 | -0.43 | info |  |
| pedal_21_0.25_level_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_0.5 | L | level_delta_db | -37.26 | -37.05 | 0.21 | info |  |
| pedal_21_0.25_level_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.73 | 0.73 | info |  |
| pedal_21_0.25_level_0.5 | S3 | thd_delta_median_db | 0.00 | -0.07 | -0.07 | info |  |
| pedal_21_0.25_level_0.5 | 220Hz −60→−3 | compression_db | -27.43 | -27.86 | -0.43 | info |  |
| pedal_21_0.25_level_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_0.75 | L | level_delta_db | -28.26 | -28.11 | 0.15 | info |  |
| pedal_21_0.25_level_0.75 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.69 | 0.69 | info |  |
| pedal_21_0.25_level_0.75 | S3 | thd_delta_median_db | 0.00 | -0.07 | -0.07 | info |  |
| pedal_21_0.25_level_0.75 | 220Hz −60→−3 | compression_db | -27.43 | -27.86 | -0.43 | info |  |
| pedal_21_0.25_level_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_1 | L | level_delta_db | -21.87 | -21.76 | 0.11 | info |  |
| pedal_21_0.25_level_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.68 | 0.68 | info |  |
| pedal_21_0.25_level_1 | S3 | thd_delta_median_db | 0.00 | -0.07 | -0.07 | info |  |
| pedal_21_0.25_level_1 | 220Hz −60→−3 | compression_db | -27.43 | -27.86 | -0.43 | info |  |
| pedal_21_0.75_level_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_0 | L | level_delta_db | -240.00 | -240.00 | 0.00 | info |  |
| pedal_21_0.75_level_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | — | — | info |  |
| pedal_21_0.75_level_0 | 220Hz −60→−3 | compression_db | -57.00 | -57.00 | 0.00 | info |  |
| pedal_21_0.75_level_0 | S3 | level0_silence_dbfs | -240.00 | -240.00 | 0.00 | ≤-100 | pass |
| pedal_21_0.75_level_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_0.25 | L | level_delta_db | -51.04 | -50.54 | 0.50 | info |  |
| pedal_21_0.75_level_0.25 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.80 | 0.80 | info |  |
| pedal_21_0.75_level_0.25 | S3 | thd_delta_median_db | 0.00 | 0.14 | 0.14 | info |  |
| pedal_21_0.75_level_0.25 | 220Hz −60→−3 | compression_db | -53.46 | -54.22 | -0.76 | info |  |
| pedal_21_0.75_level_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_0.5 | L | level_delta_db | -35.65 | -35.25 | 0.40 | info |  |
| pedal_21_0.75_level_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.81 | 0.81 | info |  |
| pedal_21_0.75_level_0.5 | S3 | thd_delta_median_db | 0.00 | 0.14 | 0.14 | info |  |
| pedal_21_0.75_level_0.5 | 220Hz −60→−3 | compression_db | -53.46 | -54.22 | -0.76 | info |  |
| pedal_21_0.75_level_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_0.75 | L | level_delta_db | -26.65 | -26.31 | 0.34 | info |  |
| pedal_21_0.75_level_0.75 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.75 | 0.75 | info |  |
| pedal_21_0.75_level_0.75 | S3 | thd_delta_median_db | 0.00 | 0.14 | 0.14 | info |  |
| pedal_21_0.75_level_0.75 | 220Hz −60→−3 | compression_db | -53.46 | -54.22 | -0.76 | info |  |
| pedal_21_0.75_level_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_1 | L | level_delta_db | -20.26 | -19.96 | 0.30 | info |  |
| pedal_21_0.75_level_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.71 | 0.71 | info |  |
| pedal_21_0.75_level_1 | S3 | thd_delta_median_db | 0.00 | 0.14 | 0.14 | info |  |
| pedal_21_0.75_level_1 | 220Hz −60→−3 | compression_db | -53.46 | -54.22 | -0.76 | info |  |
| drt_mid_A01 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A01 | L | level_delta_db | -39.93 | -39.21 | 0.72 | info |  |
| drt_mid_A02 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A02 | L | level_delta_db | -34.67 | -33.98 | 0.68 | info |  |
| drt_mid_A03 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A03 | L | level_delta_db | -33.28 | -32.87 | 0.41 | info |  |
| drt_mid_A04 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A04 | L | level_delta_db | -35.25 | -34.95 | 0.30 | info |  |
| drt_mid_A05 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A05 | L | level_delta_db | -37.96 | -38.22 | -0.26 | info |  |
| drt_mid_A06 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A06 | L | level_delta_db | -34.23 | -33.70 | 0.53 | info |  |
| drt_alloc_check | processBlock | alloc_new_calls | 0.00 | 0.00 | 0.00 | ≤0 | pass |

## Непройденные точки (0)

Нет.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
