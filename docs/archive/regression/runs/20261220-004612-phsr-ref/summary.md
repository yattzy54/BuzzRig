# Регрессия PHSR — phsr-ref

Запуск 20261220-004612, backend `plugin`, бинарник `build/buzzrig_render` (SHA-256 `53fb0f1fda5236c9…`).
Кейсов: 12 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | failed_points | 0.00 | 8.00 | 8.00 | 0 из 47 | FAIL |

## Агрегаты PHSR по точкам

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| * | * | failed_points | 0.00 | 8.00 | 8.00 | 0 из 47 | FAIL |

## Кейсы PHSR

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| phaser_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_0 | L | level_delta_db | -21.92 | -21.39 | 0.53 | info |  |
| phaser_0 | LFO | lfo_hz | 0.12 | 0.12 | 0.03 | |Δ%|≤1 | pass |
| phaser_0 | notches | avg_notches | 1.95 | 1.94 | -0.02 | ≥1.5 | pass |
| phaser_0 | n1_min_hz | notch_range_oct | 60.00 | 95.24 | 0.67 | |Δ|≤0.5 | FAIL |
| phaser_0 | n1_max_hz | notch_range_oct | 1017.08 | 988.13 | -0.04 | |Δ|≤0.5 | pass |
| phaser_0 | n2_min_hz | notch_range_oct | 240.00 | 480.00 | 1.00 | |Δ|≤0.5 | FAIL |
| phaser_0 | n2_max_hz | notch_range_oct | 4979.86 | 4979.86 | 0.00 | |Δ|≤0.5 | pass |
| phaser_0 | N2 | notch_depth_db | -12.59 | -12.75 | -0.16 | info |  |
| phaser_0 | N2/N1 | n2_n1_ratio | 4.90 | 4.90 | 0.00 | info |  |
| phaser_0 | L/R | corr_lr | 1.00 | 1.00 | 0.00 | |Δ|≤0.01 | pass |
| phaser_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_0.25 | L | level_delta_db | -21.93 | -21.39 | 0.54 | info |  |
| phaser_0.25 | LFO | lfo_hz | 0.13 | 0.13 | 0.58 | |Δ%|≤1 | pass |
| phaser_0.25 | notches | avg_notches | 1.94 | 1.95 | 0.00 | ≥1.5 | pass |
| phaser_0.25 | n1_min_hz | notch_range_oct | 60.00 | 95.24 | 0.67 | |Δ|≤0.5 | FAIL |
| phaser_0.25 | n1_max_hz | notch_range_oct | 1017.08 | 988.13 | -0.04 | |Δ|≤0.5 | pass |
| phaser_0.25 | n2_min_hz | notch_range_oct | 240.00 | 480.00 | 1.00 | |Δ|≤0.5 | FAIL |
| phaser_0.25 | n2_max_hz | notch_range_oct | 4979.86 | 4979.86 | 0.00 | |Δ|≤0.5 | pass |
| phaser_0.25 | N2 | notch_depth_db | -12.60 | -12.73 | -0.13 | info |  |
| phaser_0.25 | N2/N1 | n2_n1_ratio | 4.90 | 4.90 | 0.00 | info |  |
| phaser_0.25 | L/R | corr_lr | 1.00 | 1.00 | 0.00 | |Δ|≤0.01 | pass |
| phaser_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_0.5 | L | level_delta_db | -21.92 | -21.38 | 0.54 | info |  |
| phaser_0.5 | LFO | lfo_hz | 0.46 | 0.46 | -0.13 | |Δ%|≤1 | pass |
| phaser_0.5 | notches | avg_notches | 1.94 | 1.96 | 0.02 | ≥1.5 | pass |
| phaser_0.5 | n1_min_hz | notch_range_oct | 60.00 | 95.24 | 0.67 | |Δ|≤0.5 | FAIL |
| phaser_0.5 | n1_max_hz | notch_range_oct | 1017.08 | 988.13 | -0.04 | |Δ|≤0.5 | pass |
| phaser_0.5 | n2_min_hz | notch_range_oct | 240.00 | 480.00 | 1.00 | |Δ|≤0.5 | FAIL |
| phaser_0.5 | n2_max_hz | notch_range_oct | 4838.10 | 4979.86 | 0.04 | |Δ|≤0.5 | pass |
| phaser_0.5 | N2 | notch_depth_db | -12.54 | -12.69 | -0.14 | info |  |
| phaser_0.5 | N2/N1 | n2_n1_ratio | 4.90 | 4.90 | 0.00 | info |  |
| phaser_0.5 | L/R | corr_lr | 1.00 | 1.00 | 0.00 | |Δ|≤0.01 | pass |
| phaser_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_0.75 | L | level_delta_db | -21.93 | -21.37 | 0.56 | info |  |
| phaser_0.75 | LFO | lfo_hz | 2.55 | 2.55 | 0.01 | |Δ%|≤1 | pass |
| phaser_0.75 | notches | avg_notches | 3.37 | 2.51 | -0.86 | ≥1.5 | pass |
| phaser_0.75 | n1_min_hz | notch_range_oct | 60.00 | 77.81 | 0.37 | |Δ|≤0.5 | pass |
| phaser_0.75 | n1_max_hz | notch_range_oct | 960.00 | 906.12 | -0.08 | |Δ|≤0.5 | pass |
| phaser_0.75 | n2_min_hz | notch_range_oct | 240.00 | 480.00 | 1.00 | |Δ|≤0.5 | FAIL |
| phaser_0.75 | n2_max_hz | notch_range_oct | 4700.37 | 4566.56 | -0.04 | |Δ|≤0.5 | pass |
| phaser_0.75 | N2 | notch_depth_db | -12.66 | -12.80 | -0.14 | info |  |
| phaser_0.75 | N2/N1 | n2_n1_ratio | 5.04 | 5.04 | 0.00 | info |  |
| phaser_0.75 | L/R | corr_lr | 1.00 | 1.00 | 0.00 | |Δ|≤0.01 | pass |
| phaser_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_1 | L | level_delta_db | -21.88 | -21.32 | 0.55 | info |  |
| phaser_1 | LFO | lfo_hz | 10.00 | 10.00 | -0.00 | |Δ%|≤1 | pass |
| phaser_1 | notches | avg_notches | 5.43 | 5.12 | -0.31 | ≥1.5 | pass |
| phaser_1 | n1_min_hz | notch_range_oct | 60.00 | 60.00 | 0.00 | |Δ|≤0.5 | pass |
| phaser_1 | n1_max_hz | notch_range_oct | 570.82 | 570.82 | 0.00 | |Δ|≤0.5 | pass |
| phaser_1 | n2_min_hz | notch_range_oct | 240.00 | 370.13 | 0.62 | |Δ|≤0.5 | FAIL |
| phaser_1 | n2_max_hz | notch_range_oct | 2715.29 | 2794.85 | 0.04 | |Δ|≤0.5 | pass |
| phaser_1 | N2 | notch_depth_db | -12.90 | -13.05 | -0.15 | info |  |
| phaser_1 | N2/N1 | n2_n1_ratio | 5.34 | 5.19 | -0.15 | info |  |
| phaser_1 | L/R | corr_lr | 1.00 | 1.00 | 0.00 | |Δ|≤0.01 | pass |
| phaser_mid_A01 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_mid_A01 | L | level_delta_db | -37.02 | -37.01 | 0.01 | info |  |
| phaser_mid_A02 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_mid_A02 | L | level_delta_db | -31.46 | -31.48 | -0.01 | info |  |
| phaser_mid_A03 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_mid_A03 | L | level_delta_db | -30.24 | -30.34 | -0.10 | info |  |
| phaser_mid_A04 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_mid_A04 | L | level_delta_db | -38.02 | -37.78 | 0.24 | info |  |
| phaser_mid_A05 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_mid_A05 | L | level_delta_db | -46.27 | -46.01 | 0.26 | info |  |
| phaser_mid_A06 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_mid_A06 | L | level_delta_db | -28.72 | -28.51 | 0.21 | info |  |
| phsr_alloc_check | processBlock | alloc_new_calls | 0.00 | 0.00 | 0.00 | ≤0 | pass |

## Непройденные точки (8)

| Кейс | Режим | Formant | Точка | Метрика | Эталон | Кандидат | Δ | Допуск |
|---|---|---:|---|---|---:|---:|---:|---|
| phaser_0 | plugin |  | n2_min_hz | notch_range_oct | 240.00 | 480.00 | 1.00 | |Δ|≤0.5 |
| phaser_0.25 | plugin |  | n2_min_hz | notch_range_oct | 240.00 | 480.00 | 1.00 | |Δ|≤0.5 |
| phaser_0.5 | plugin |  | n2_min_hz | notch_range_oct | 240.00 | 480.00 | 1.00 | |Δ|≤0.5 |
| phaser_0.75 | plugin |  | n2_min_hz | notch_range_oct | 240.00 | 480.00 | 1.00 | |Δ|≤0.5 |
| phaser_0 | plugin |  | n1_min_hz | notch_range_oct | 60.00 | 95.24 | 0.67 | |Δ|≤0.5 |
| phaser_0.25 | plugin |  | n1_min_hz | notch_range_oct | 60.00 | 95.24 | 0.67 | |Δ|≤0.5 |
| phaser_0.5 | plugin |  | n1_min_hz | notch_range_oct | 60.00 | 95.24 | 0.67 | |Δ|≤0.5 |
| phaser_1 | plugin |  | n2_min_hz | notch_range_oct | 240.00 | 370.13 | 0.62 | |Δ|≤0.5 |

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
