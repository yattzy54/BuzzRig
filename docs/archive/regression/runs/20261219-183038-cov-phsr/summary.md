# Регрессия PHSR — cov-phsr

Запуск 20261219-183038, backend `plugin`, бинарник `build/buzzrig_render` (SHA-256 `46141715481d249b…`).
Кейсов: 12 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | failed_points | 0.00 | 6.00 | 6.00 | 0 из 47 | FAIL |

## Агрегаты PHSR по точкам

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| * | * | failed_points | 0.00 | 6.00 | 6.00 | 0 из 47 | FAIL |

## Кейсы PHSR

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| phaser_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_0 | L | level_delta_db | -21.92 | -23.39 | -1.47 | info |  |
| phaser_0 | LFO | lfo_hz | 0.12 | 0.12 | 0.04 | |Δ%|≤1 | pass |
| phaser_0 | notches | avg_notches | 1.95 | 2.84 | 0.88 | ≥1.5 | pass |
| phaser_0 | n1_min_hz | notch_range_oct | 60.00 | 75.60 | 0.33 | |Δ|≤0.5 | pass |
| phaser_0 | n1_max_hz | notch_range_oct | 1017.08 | 988.13 | -0.04 | |Δ|≤0.5 | pass |
| phaser_0 | n2_min_hz | notch_range_oct | 240.00 | 494.07 | 1.04 | |Δ|≤0.5 | FAIL |
| phaser_0 | n2_max_hz | notch_range_oct | 4979.86 | 6095.62 | 0.29 | |Δ|≤0.5 | pass |
| phaser_0 | N2 | notch_depth_db | -12.59 | -16.32 | -3.73 | info |  |
| phaser_0 | N2/N1 | n2_n1_ratio | 4.90 | 6.35 | 1.45 | info |  |
| phaser_0 | L/R | corr_lr | 1.00 | 1.00 | 0.00 | |Δ|≤0.01 | pass |
| phaser_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_0.25 | L | level_delta_db | -21.93 | -23.38 | -1.45 | info |  |
| phaser_0.25 | LFO | lfo_hz | 0.13 | 0.13 | 0.58 | |Δ%|≤1 | pass |
| phaser_0.25 | notches | avg_notches | 1.94 | 2.88 | 0.93 | ≥1.5 | pass |
| phaser_0.25 | n1_min_hz | notch_range_oct | 60.00 | 73.44 | 0.29 | |Δ|≤0.5 | pass |
| phaser_0.25 | n1_max_hz | notch_range_oct | 1017.08 | 988.13 | -0.04 | |Δ|≤0.5 | pass |
| phaser_0.25 | n2_min_hz | notch_range_oct | 240.00 | 494.07 | 1.04 | |Δ|≤0.5 | FAIL |
| phaser_0.25 | n2_max_hz | notch_range_oct | 4979.86 | 6095.62 | 0.29 | |Δ|≤0.5 | pass |
| phaser_0.25 | N2 | notch_depth_db | -12.60 | -16.30 | -3.70 | info |  |
| phaser_0.25 | N2/N1 | n2_n1_ratio | 4.90 | 6.35 | 1.45 | info |  |
| phaser_0.25 | L/R | corr_lr | 1.00 | 1.00 | 0.00 | |Δ|≤0.01 | pass |
| phaser_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_0.5 | L | level_delta_db | -21.92 | -23.37 | -1.45 | info |  |
| phaser_0.5 | LFO | lfo_hz | 0.46 | 0.46 | -0.13 | |Δ%|≤1 | pass |
| phaser_0.5 | notches | avg_notches | 1.94 | 2.84 | 0.91 | ≥1.5 | pass |
| phaser_0.5 | n1_min_hz | notch_range_oct | 60.00 | 75.60 | 0.33 | |Δ|≤0.5 | pass |
| phaser_0.5 | n1_max_hz | notch_range_oct | 1017.08 | 988.13 | -0.04 | |Δ|≤0.5 | pass |
| phaser_0.5 | n2_min_hz | notch_range_oct | 240.00 | 508.54 | 1.08 | |Δ|≤0.5 | FAIL |
| phaser_0.5 | n2_max_hz | notch_range_oct | 4838.10 | 6095.62 | 0.33 | |Δ|≤0.5 | pass |
| phaser_0.5 | N2 | notch_depth_db | -12.54 | -16.35 | -3.80 | info |  |
| phaser_0.5 | N2/N1 | n2_n1_ratio | 4.90 | 6.35 | 1.45 | info |  |
| phaser_0.5 | L/R | corr_lr | 1.00 | 1.00 | 0.00 | |Δ|≤0.01 | pass |
| phaser_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_0.75 | L | level_delta_db | -21.93 | -23.37 | -1.45 | info |  |
| phaser_0.75 | LFO | lfo_hz | 2.55 | 2.55 | 0.01 | |Δ%|≤1 | pass |
| phaser_0.75 | notches | avg_notches | 3.37 | 5.00 | 1.62 | ≥1.5 | pass |
| phaser_0.75 | n1_min_hz | notch_range_oct | 60.00 | 71.35 | 0.25 | |Δ|≤0.5 | pass |
| phaser_0.75 | n1_max_hz | notch_range_oct | 960.00 | 988.13 | 0.04 | |Δ|≤0.5 | pass |
| phaser_0.75 | n2_min_hz | notch_range_oct | 240.00 | 466.34 | 0.96 | |Δ|≤0.5 | FAIL |
| phaser_0.75 | n2_max_hz | notch_range_oct | 4700.37 | 6095.62 | 0.37 | |Δ|≤0.5 | pass |
| phaser_0.75 | N2 | notch_depth_db | -12.66 | -16.88 | -4.22 | info |  |
| phaser_0.75 | N2/N1 | n2_n1_ratio | 5.04 | 6.35 | 1.31 | info |  |
| phaser_0.75 | L/R | corr_lr | 1.00 | 1.00 | 0.00 | |Δ|≤0.01 | pass |
| phaser_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_1 | L | level_delta_db | -21.88 | -23.37 | -1.50 | info |  |
| phaser_1 | LFO | lfo_hz | 10.00 | 10.00 | -0.00 | |Δ%|≤1 | pass |
| phaser_1 | notches | avg_notches | 5.43 | 7.95 | 2.52 | ≥1.5 | pass |
| phaser_1 | n1_min_hz | notch_range_oct | 60.00 | 60.00 | 0.00 | |Δ|≤0.5 | pass |
| phaser_1 | n1_max_hz | notch_range_oct | 570.82 | 1046.89 | 0.88 | |Δ|≤0.5 | FAIL |
| phaser_1 | n2_min_hz | notch_range_oct | 240.00 | 277.28 | 0.21 | |Δ|≤0.5 | pass |
| phaser_1 | n2_max_hz | notch_range_oct | 2715.29 | 6274.24 | 1.21 | |Δ|≤0.5 | FAIL |
| phaser_1 | N2 | notch_depth_db | -12.90 | -18.01 | -5.11 | info |  |
| phaser_1 | N2/N1 | n2_n1_ratio | 5.34 | 6.54 | 1.20 | info |  |
| phaser_1 | L/R | corr_lr | 1.00 | 1.00 | 0.00 | |Δ|≤0.01 | pass |
| phaser_mid_A01 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_mid_A01 | L | level_delta_db | -37.02 | -40.04 | -3.02 | info |  |
| phaser_mid_A02 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_mid_A02 | L | level_delta_db | -31.46 | -34.28 | -2.81 | info |  |
| phaser_mid_A03 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_mid_A03 | L | level_delta_db | -30.24 | -32.55 | -2.32 | info |  |
| phaser_mid_A04 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_mid_A04 | L | level_delta_db | -38.02 | -41.54 | -3.52 | info |  |
| phaser_mid_A05 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_mid_A05 | L | level_delta_db | -46.27 | -49.06 | -2.80 | info |  |
| phaser_mid_A06 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_mid_A06 | L | level_delta_db | -28.72 | -31.47 | -2.75 | info |  |
| phsr_alloc_check | processBlock | alloc_new_calls | 0.00 | 0.00 | 0.00 | ≤0 | pass |

## Непройденные точки (6)

| Кейс | Режим | Formant | Точка | Метрика | Эталон | Кандидат | Δ | Допуск |
|---|---|---:|---|---|---:|---:|---:|---|
| phaser_1 | plugin |  | n2_max_hz | notch_range_oct | 2715.29 | 6274.24 | 1.21 | |Δ|≤0.5 |
| phaser_0.5 | plugin |  | n2_min_hz | notch_range_oct | 240.00 | 508.54 | 1.08 | |Δ|≤0.5 |
| phaser_0 | plugin |  | n2_min_hz | notch_range_oct | 240.00 | 494.07 | 1.04 | |Δ|≤0.5 |
| phaser_0.25 | plugin |  | n2_min_hz | notch_range_oct | 240.00 | 494.07 | 1.04 | |Δ|≤0.5 |
| phaser_0.75 | plugin |  | n2_min_hz | notch_range_oct | 240.00 | 466.34 | 0.96 | |Δ|≤0.5 |
| phaser_1 | plugin |  | n1_max_hz | notch_range_oct | 570.82 | 1046.89 | 0.88 | |Δ|≤0.5 |

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
