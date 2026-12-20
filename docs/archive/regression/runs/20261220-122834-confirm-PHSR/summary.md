# Регрессия PHSR — confirm-PHSR

Запуск 20261220-122834, backend `plugin`, бинарник `build/buzzrig_render` (SHA-256 `a8a715f74870ffa7…`).
Кейсов: 12 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | sweep_narrow_oct | 0.00 | 0.00 | 0.00 | |Δ|≤0.2 | pass |
| plugin | sweep_narrow_oct | 0.00 | 0.00 | 0.00 | |Δ|≤0.2 | pass |
| plugin | sweep_narrow_oct | 0.00 | 0.00 | 0.00 | |Δ|≤0.2 | pass |
| plugin | sweep_narrow_oct | -0.04 | 0.00 | 0.04 | |Δ|≤0.2 | pass |
| plugin | sweep_narrow_oct | -0.08 | -0.08 | 0.00 | |Δ|≤0.2 | pass |
| plugin | sweep_narrow_oct | -0.08 | -0.08 | 0.00 | |Δ|≤0.2 | pass |
| plugin | sweep_narrow_oct | -0.83 | -0.79 | 0.04 | |Δ|≤0.2 | pass |
| plugin | sweep_narrow_oct | -0.87 | -0.83 | 0.04 | |Δ|≤0.2 | pass |
| plugin | failed_points | 0.00 | 0.00 | 0.00 | 0 из 68 | pass |

## Агрегаты PHSR по точкам

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| * | phaser_0.25 n1_max_hz / phaser_0 | sweep_narrow_oct | 0.00 | 0.00 | 0.00 | |Δ|≤0.2 | pass |
| * | phaser_0.25 n2_max_hz / phaser_0 | sweep_narrow_oct | 0.00 | 0.00 | 0.00 | |Δ|≤0.2 | pass |
| * | phaser_0.5 n1_max_hz / phaser_0 | sweep_narrow_oct | 0.00 | 0.00 | 0.00 | |Δ|≤0.2 | pass |
| * | phaser_0.5 n2_max_hz / phaser_0 | sweep_narrow_oct | -0.04 | 0.00 | 0.04 | |Δ|≤0.2 | pass |
| * | phaser_0.75 n1_max_hz / phaser_0 | sweep_narrow_oct | -0.08 | -0.08 | 0.00 | |Δ|≤0.2 | pass |
| * | phaser_0.75 n2_max_hz / phaser_0 | sweep_narrow_oct | -0.08 | -0.08 | 0.00 | |Δ|≤0.2 | pass |
| * | phaser_1 n1_max_hz / phaser_0 | sweep_narrow_oct | -0.83 | -0.79 | 0.04 | |Δ|≤0.2 | pass |
| * | phaser_1 n2_max_hz / phaser_0 | sweep_narrow_oct | -0.87 | -0.83 | 0.04 | |Δ|≤0.2 | pass |
| * | * | failed_points | 0.00 | 0.00 | 0.00 | 0 из 68 | pass |

## Кейсы PHSR

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| phaser_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_0 | L | level_delta_db | -21.92 | -21.39 | 0.53 | info |  |
| phaser_0 | LFO | lfo_hz | 0.12 | 0.12 | 0.04 | |Δ%|≤1 | pass |
| phaser_0 | notches | avg_notches | 1.99 | 1.92 | -0.07 | ≥1.5 | pass |
| phaser_0 | n1_min_hz | notch_range_oct | 71.35 | 95.24 | 0.42 | |Δ|≤0.5 | pass |
| phaser_0 | n1_max_hz | notch_range_oct | 1017.08 | 988.13 | -0.04 | |Δ|≤0.5 | pass |
| phaser_0 | n2_min_hz | notch_range_oct | 466.34 | 480.00 | 0.04 | |Δ|≤0.5 | pass |
| phaser_0 | n2_max_hz | notch_range_oct | 4979.86 | 4979.86 | 0.00 | |Δ|≤0.5 | pass |
| phaser_0 | N2 | notch_depth_db | -12.57 | -12.73 | -0.17 | |Δ|≤1.5 | pass |
| phaser_0 | N1..N2 | inter_peak_db | 4.47 | 4.56 | 0.09 | |Δ|≤1 | pass |
| phaser_0 | N2/N1 | n2_n1_ratio | 4.90 | 4.90 | 0.00 | |Δ|≤0.3 | pass |
| phaser_0 | L/R | corr_lr | 1.00 | 1.00 | 0.00 | |Δ|≤0.01 | pass |
| phaser_0.25 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_0.25 | L | level_delta_db | -21.93 | -21.39 | 0.54 | info |  |
| phaser_0.25 | LFO | lfo_hz | 0.13 | 0.13 | 0.58 | |Δ%|≤1 | pass |
| phaser_0.25 | notches | avg_notches | 1.98 | 1.92 | -0.05 | ≥1.5 | pass |
| phaser_0.25 | n1_min_hz | notch_range_oct | 71.35 | 95.24 | 0.42 | |Δ|≤0.5 | pass |
| phaser_0.25 | n1_max_hz | notch_range_oct | 1017.08 | 988.13 | -0.04 | |Δ|≤0.5 | pass |
| phaser_0.25 | n2_min_hz | notch_range_oct | 466.34 | 480.00 | 0.04 | |Δ|≤0.5 | pass |
| phaser_0.25 | n2_max_hz | notch_range_oct | 4979.86 | 4979.86 | 0.00 | |Δ|≤0.5 | pass |
| phaser_0.25 | N2 | notch_depth_db | -12.58 | -12.71 | -0.13 | |Δ|≤1.5 | pass |
| phaser_0.25 | N1..N2 | inter_peak_db | 4.49 | 4.53 | 0.04 | |Δ|≤1 | pass |
| phaser_0.25 | N2/N1 | n2_n1_ratio | 4.90 | 4.90 | 0.00 | |Δ|≤0.3 | pass |
| phaser_0.25 | L/R | corr_lr | 1.00 | 1.00 | 0.00 | |Δ|≤0.01 | pass |
| phaser_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_0.5 | L | level_delta_db | -21.92 | -21.38 | 0.54 | info |  |
| phaser_0.5 | LFO | lfo_hz | 0.46 | 0.46 | -0.13 | |Δ%|≤1 | pass |
| phaser_0.5 | notches | avg_notches | 1.97 | 1.94 | -0.03 | ≥1.5 | pass |
| phaser_0.5 | n1_min_hz | notch_range_oct | 71.35 | 95.24 | 0.42 | |Δ|≤0.5 | pass |
| phaser_0.5 | n1_max_hz | notch_range_oct | 1017.08 | 988.13 | -0.04 | |Δ|≤0.5 | pass |
| phaser_0.5 | n2_min_hz | notch_range_oct | 466.34 | 480.00 | 0.04 | |Δ|≤0.5 | pass |
| phaser_0.5 | n2_max_hz | notch_range_oct | 4838.10 | 4979.86 | 0.04 | |Δ|≤0.5 | pass |
| phaser_0.5 | N2 | notch_depth_db | -12.53 | -12.66 | -0.14 | |Δ|≤1.5 | pass |
| phaser_0.5 | N1..N2 | inter_peak_db | 4.36 | 4.46 | 0.10 | |Δ|≤1 | pass |
| phaser_0.5 | N2/N1 | n2_n1_ratio | 4.90 | 4.90 | 0.00 | |Δ|≤0.3 | pass |
| phaser_0.5 | L/R | corr_lr | 1.00 | 1.00 | 0.00 | |Δ|≤0.01 | pass |
| phaser_0.75 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_0.75 | L | level_delta_db | -21.93 | -21.37 | 0.56 | info |  |
| phaser_0.75 | LFO | lfo_hz | 2.55 | 2.55 | 0.01 | |Δ%|≤1 | pass |
| phaser_0.75 | notches | avg_notches | 3.43 | 2.50 | -0.93 | ≥1.5 | pass |
| phaser_0.75 | n1_min_hz | notch_range_oct | 77.81 | 77.81 | 0.00 | |Δ|≤0.5 | pass |
| phaser_0.75 | n1_max_hz | notch_range_oct | 960.00 | 932.67 | -0.04 | |Δ|≤0.5 | pass |
| phaser_0.75 | n2_min_hz | notch_range_oct | 523.44 | 480.00 | -0.13 | |Δ|≤0.5 | pass |
| phaser_0.75 | n2_max_hz | notch_range_oct | 4700.37 | 4700.37 | 0.00 | |Δ|≤0.5 | pass |
| phaser_0.75 | N2 | notch_depth_db | -12.65 | -12.78 | -0.14 | |Δ|≤1.5 | pass |
| phaser_0.75 | N1..N2 | inter_peak_db | 4.33 | 4.39 | 0.05 | |Δ|≤1 | pass |
| phaser_0.75 | N2/N1 | n2_n1_ratio | 5.04 | 5.04 | 0.00 | |Δ|≤0.3 | pass |
| phaser_0.75 | L/R | corr_lr | 1.00 | 1.00 | 0.00 | |Δ|≤0.01 | pass |
| phaser_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_1 | L | level_delta_db | -21.88 | -21.32 | 0.56 | info |  |
| phaser_1 | LFO | lfo_hz | 10.00 | 10.00 | -0.00 | |Δ%|≤1 | pass |
| phaser_1 | notches | avg_notches | 5.52 | 5.14 | -0.38 | ≥1.5 | pass |
| phaser_1 | n1_min_hz | notch_range_oct | 92.53 | 130.86 | 0.50 | |Δ|≤0.5 (info) |  |
| phaser_1 | n1_max_hz | notch_range_oct | 570.82 | 570.82 | 0.00 | |Δ|≤0.5 | pass |
| phaser_1 | n2_min_hz | notch_range_oct | 570.82 | 880.32 | 0.62 | |Δ|≤0.5 (info) |  |
| phaser_1 | n2_max_hz | notch_range_oct | 2715.29 | 2794.85 | 0.04 | |Δ|≤0.5 | pass |
| phaser_1 | N2 | notch_depth_db | -12.87 | -13.03 | -0.15 | |Δ|≤1.5 | pass |
| phaser_1 | N1..N2 | inter_peak_db | 4.15 | 4.29 | 0.14 | |Δ|≤1 | pass |
| phaser_1 | N2/N1 | n2_n1_ratio | 5.34 | 5.19 | -0.15 | |Δ|≤0.3 | pass |
| phaser_1 | L/R | corr_lr | 1.00 | 1.00 | 0.00 | |Δ|≤0.01 | pass |
| phaser_mid_A01 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_mid_A01 | L | level_delta_db | -37.02 | -37.01 | 0.01 | info |  |
| phaser_mid_A02 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_mid_A02 | L | level_delta_db | -31.46 | -31.49 | -0.02 | info |  |
| phaser_mid_A03 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_mid_A03 | L | level_delta_db | -30.24 | -30.34 | -0.11 | info |  |
| phaser_mid_A04 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_mid_A04 | L | level_delta_db | -38.02 | -37.75 | 0.27 | info |  |
| phaser_mid_A05 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_mid_A05 | L | level_delta_db | -46.27 | -46.03 | 0.23 | info |  |
| phaser_mid_A06 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| phaser_mid_A06 | L | level_delta_db | -28.72 | -28.52 | 0.21 | info |  |
| phsr_alloc_check | processBlock | alloc_new_calls | 0.00 | 0.00 | 0.00 | ≤0 | pass |

## Непройденные точки (0)

Нет.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
