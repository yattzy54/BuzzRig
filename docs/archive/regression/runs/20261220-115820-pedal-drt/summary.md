# Регрессия DRT — pedal-drt

Запуск 20261220-115820, backend `plugin`, бинарник `/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/buzzrig_render.drt` (SHA-256 `c221d371dc063f69…`).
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
| plugin | tone_direction_db | -17.72 | -21.45 | -3.73 | знак как у эталона, |cand|≥1 | pass |
| plugin | tone_direction_db | -17.40 | -21.25 | -3.85 | знак как у эталона, |cand|≥1 | pass |
| plugin | even_h2_max_dbc | -21.80 | -81.66 | -59.85 | ≤-90 | FAIL |
| plugin | failed_points | 0.00 | 1.00 | 1.00 | 0 из 44 | FAIL |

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
| * | drive 0.5 | tone_direction_db | -17.72 | -21.45 | -3.73 | знак как у эталона, |cand|≥1 | pass |
| * | drive 1 | tone_direction_db | -17.40 | -21.25 | -3.85 | знак как у эталона, |cand|≥1 | pass |
| * | S3 220/1000 Hz | even_h2_max_dbc | -21.80 | -81.66 | -59.85 | ≤-90 | FAIL |
| * | * | failed_points | 0.00 | 1.00 | 1.00 | 0 из 44 | FAIL |

## Кейсы DRT

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| pedal_21_0_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_0 | L | level_delta_db | -39.51 | -39.01 | 0.50 | info |  |
| pedal_21_0_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.50 | 0.50 | info |  |
| pedal_21_0_0 | S3 | thd_delta_median_db | 0.00 | -0.14 | -0.14 | info |  |
| pedal_21_0_0 | 220Hz −60→−3 | compression_db | -10.84 | -11.17 | -0.33 | info |  |
| pedal_21_0_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_0.5 | L | level_delta_db | -40.32 | -39.59 | 0.73 | info |  |
| pedal_21_0_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.69 | 0.69 | info |  |
| pedal_21_0_0.5 | S3 | thd_delta_median_db | 0.00 | -0.04 | -0.04 | info |  |
| pedal_21_0_0.5 | 220Hz −60→−3 | compression_db | -10.89 | -11.16 | -0.27 | info |  |
| pedal_21_0_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_1 | L | level_delta_db | -41.84 | -40.18 | 1.66 | info |  |
| pedal_21_0_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.53 | 1.53 | info |  |
| pedal_21_0_1 | S3 | thd_delta_median_db | 0.00 | 0.04 | 0.04 | info |  |
| pedal_21_0_1 | 220Hz −60→−3 | compression_db | -11.11 | -11.20 | -0.09 | info |  |
| pedal_21_0_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_S4_-18 | L | level_delta_db | -40.88 | -40.52 | 0.36 | info |  |
| pedal_21_0_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0_S5 | L | level_delta_db | -38.98 | -38.32 | 0.66 | info |  |
| pedal_21_0_S5 | S5 | imd_abs_delta_median_db | 0.00 | 0.96 | 0.96 | info |  |
| pedal_21_0.5_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_0 | L | level_delta_db | -35.16 | -35.01 | 0.15 | info |  |
| pedal_21_0.5_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.06 | 0.06 | info |  |
| pedal_21_0.5_0 | S3 | thd_delta_median_db | 0.00 | -0.09 | -0.09 | info |  |
| pedal_21_0.5_0 | 220Hz −60→−3 | compression_db | -44.41 | -44.79 | -0.38 | info |  |
| pedal_21_0.5_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_0.5 | L | level_delta_db | -36.12 | -35.66 | 0.46 | info |  |
| pedal_21_0.5_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.66 | 0.66 | info |  |
| pedal_21_0.5_0.5 | S3 | thd_delta_median_db | 0.00 | 0.12 | 0.12 | info |  |
| pedal_21_0.5_0.5 | 220Hz −60→−3 | compression_db | -44.60 | -44.85 | -0.25 | info |  |
| pedal_21_0.5_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_1 | L | level_delta_db | -37.90 | -36.33 | 1.57 | info |  |
| pedal_21_0.5_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.31 | 1.31 | info |  |
| pedal_21_0.5_1 | S3 | thd_delta_median_db | 0.00 | 0.82 | 0.82 | info |  |
| pedal_21_0.5_1 | 220Hz −60→−3 | compression_db | -45.04 | -45.05 | -0.01 | info |  |
| pedal_21_0.5_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_S4_-18 | L | level_delta_db | -35.36 | -34.73 | 0.63 | info |  |
| pedal_21_0.5_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.5_S5 | L | level_delta_db | -33.75 | -33.30 | 0.45 | info |  |
| pedal_21_0.5_S5 | S5 | imd_abs_delta_median_db | 0.00 | 3.34 | 3.34 | info |  |
| pedal_21_1_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_0 | L | level_delta_db | -34.65 | -34.41 | 0.24 | info |  |
| pedal_21_1_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.06 | 0.06 | info |  |
| pedal_21_1_0 | S3 | thd_delta_median_db | 0.00 | -0.02 | -0.02 | info |  |
| pedal_21_1_0 | 220Hz −60→−3 | compression_db | -55.48 | -56.00 | -0.51 | info |  |
| pedal_21_1_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_0.5 | L | level_delta_db | -35.41 | -35.02 | 0.39 | info |  |
| pedal_21_1_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.32 | 0.32 | info |  |
| pedal_21_1_0.5 | S3 | thd_delta_median_db | 0.00 | 0.16 | 0.16 | info |  |
| pedal_21_1_0.5 | 220Hz −60→−3 | compression_db | -55.64 | -56.06 | -0.42 | info |  |
| pedal_21_1_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_1 | L | level_delta_db | -36.87 | -35.66 | 1.21 | info |  |
| pedal_21_1_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 1.29 | 1.29 | info |  |
| pedal_21_1_1 | S3 | thd_delta_median_db | 0.00 | 0.87 | 0.87 | info |  |
| pedal_21_1_1 | 220Hz −60→−3 | compression_db | -55.92 | -56.25 | -0.33 | info |  |
| pedal_21_1_S4_-18 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_S4_-18 | L | level_delta_db | -35.51 | -34.67 | 0.84 | info |  |
| pedal_21_1_S5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_1_S5 | L | level_delta_db | -33.59 | -33.18 | 0.41 | info |  |
| pedal_21_1_S5 | S5 | imd_abs_delta_median_db | 0.00 | 3.40 | 3.40 | info |  |
| pedal_21_0.25_level_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_0 | L | level_delta_db | -240.00 | -240.00 | 0.00 | info |  |
| pedal_21_0.25_level_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | — | — | info |  |
| pedal_21_0.25_level_0 | 220Hz −60→−3 | compression_db | -57.00 | -57.00 | 0.00 | info |  |
| pedal_21_0.25_level_0 | S3 | level0_silence_dbfs | -240.00 | -240.00 | 0.00 | ≤-100 | pass |
| pedal_21_0.25_level_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_0.25 | L | level_delta_db | -52.65 | -52.09 | 0.56 | info |  |
| pedal_21_0.25_level_0.25 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.94 | 0.94 | info |  |
| pedal_21_0.25_level_0.25 | S3 | thd_delta_median_db | 0.00 | 0.30 | 0.30 | info |  |
| pedal_21_0.25_level_0.25 | 220Hz −60→−3 | compression_db | -27.43 | -27.94 | -0.51 | info |  |
| pedal_21_0.25_level_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_0.5 | L | level_delta_db | -37.26 | -36.80 | 0.46 | info |  |
| pedal_21_0.25_level_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.84 | 0.84 | info |  |
| pedal_21_0.25_level_0.5 | S3 | thd_delta_median_db | 0.00 | 0.30 | 0.30 | info |  |
| pedal_21_0.25_level_0.5 | 220Hz −60→−3 | compression_db | -27.43 | -27.94 | -0.51 | info |  |
| pedal_21_0.25_level_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_0.75 | L | level_delta_db | -28.26 | -27.85 | 0.40 | info |  |
| pedal_21_0.25_level_0.75 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.78 | 0.78 | info |  |
| pedal_21_0.25_level_0.75 | S3 | thd_delta_median_db | 0.00 | 0.30 | 0.30 | info |  |
| pedal_21_0.25_level_0.75 | 220Hz −60→−3 | compression_db | -27.43 | -27.94 | -0.51 | info |  |
| pedal_21_0.25_level_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.25_level_1 | L | level_delta_db | -21.87 | -21.51 | 0.36 | info |  |
| pedal_21_0.25_level_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.75 | 0.75 | info |  |
| pedal_21_0.25_level_1 | S3 | thd_delta_median_db | 0.00 | 0.30 | 0.30 | info |  |
| pedal_21_0.25_level_1 | 220Hz −60→−3 | compression_db | -27.43 | -27.94 | -0.51 | info |  |
| pedal_21_0.75_level_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_0 | L | level_delta_db | -240.00 | -240.00 | 0.00 | info |  |
| pedal_21_0.75_level_0 | S3 | seg_rms_abs_delta_median_db | 0.00 | — | — | info |  |
| pedal_21_0.75_level_0 | 220Hz −60→−3 | compression_db | -57.00 | -57.00 | 0.00 | info |  |
| pedal_21_0.75_level_0 | S3 | level0_silence_dbfs | -240.00 | -240.00 | 0.00 | ≤-100 | pass |
| pedal_21_0.75_level_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_0.25 | L | level_delta_db | -51.04 | -50.46 | 0.58 | info |  |
| pedal_21_0.75_level_0.25 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.78 | 0.78 | info |  |
| pedal_21_0.75_level_0.25 | S3 | thd_delta_median_db | 0.00 | 0.23 | 0.23 | info |  |
| pedal_21_0.75_level_0.25 | 220Hz −60→−3 | compression_db | -53.46 | -54.26 | -0.80 | info |  |
| pedal_21_0.75_level_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_0.5 | L | level_delta_db | -35.65 | -35.17 | 0.48 | info |  |
| pedal_21_0.75_level_0.5 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.78 | 0.78 | info |  |
| pedal_21_0.75_level_0.5 | S3 | thd_delta_median_db | 0.00 | 0.23 | 0.23 | info |  |
| pedal_21_0.75_level_0.5 | 220Hz −60→−3 | compression_db | -53.46 | -54.26 | -0.80 | info |  |
| pedal_21_0.75_level_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_0.75 | L | level_delta_db | -26.65 | -26.22 | 0.43 | info |  |
| pedal_21_0.75_level_0.75 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.75 | 0.75 | info |  |
| pedal_21_0.75_level_0.75 | S3 | thd_delta_median_db | 0.00 | 0.23 | 0.23 | info |  |
| pedal_21_0.75_level_0.75 | 220Hz −60→−3 | compression_db | -53.46 | -54.26 | -0.80 | info |  |
| pedal_21_0.75_level_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| pedal_21_0.75_level_1 | L | level_delta_db | -20.26 | -19.88 | 0.39 | info |  |
| pedal_21_0.75_level_1 | S3 | seg_rms_abs_delta_median_db | 0.00 | 0.71 | 0.71 | info |  |
| pedal_21_0.75_level_1 | S3 | thd_delta_median_db | 0.00 | 0.23 | 0.23 | info |  |
| pedal_21_0.75_level_1 | 220Hz −60→−3 | compression_db | -53.46 | -54.26 | -0.80 | info |  |
| drt_mid_A01 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A01 | L | level_delta_db | -39.93 | -39.27 | 0.65 | info |  |
| drt_mid_A02 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A02 | L | level_delta_db | -34.67 | -34.00 | 0.66 | info |  |
| drt_mid_A03 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A03 | L | level_delta_db | -33.28 | -32.86 | 0.42 | info |  |
| drt_mid_A04 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A04 | L | level_delta_db | -35.25 | -34.62 | 0.63 | info |  |
| drt_mid_A05 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A05 | L | level_delta_db | -37.96 | -37.72 | 0.23 | info |  |
| drt_mid_A06 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| drt_mid_A06 | L | level_delta_db | -34.23 | -33.68 | 0.55 | info |  |
| drt_alloc_check | processBlock | alloc_new_calls | 0.00 | 0.00 | 0.00 | ≤0 | pass |

## Непройденные точки (0)

Нет.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
