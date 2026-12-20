# Регрессия WOWAuto — cov2-final-wowauto

Запуск 20261220-120331, backend `plugin`, бинарник `/private/tmp/claude-501/s/724825147025/scratchpad/regress2/render_final` (SHA-256 `3e316fadf1647deb…`).
Кейсов: 15 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | failed_points | 0.00 | 0.00 | 0.00 | 0 из 73 | pass |

## Агрегаты WOWAuto по точкам

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| * | * | failed_points | 0.00 | 0.00 | 0.00 | 0 из 73 | pass |

## Кейсы WOWAuto

| Кейс | Точка | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---|---:|---:|---:|---|---|
| auto_wow_holds_1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_holds_1 | L | level_delta_db | -21.70 | -21.72 | -0.02 | info |  |
| auto_wow_holds_1 | static (806 окон) | static_med_cents | 0.00 | 0.09 | 0.09 | ≤2 | pass |
| auto_wow_holds_1 | static | static_p95_cents | 0.00 | 0.49 | 0.49 | ≤3 | pass |
| auto_wow_holds_1 | motion (23 окон) | motion_med_cents | 0.00 | 2.67 | 2.67 | ≤15 | pass |
| auto_wow_holds_1 | motion | motion_p95_cents | 0.00 | 234.01 | 234.01 | info |  |
| auto_wow_holds_1 | motion | lag_ms | 0.00 | 2.09 | 2.09 | |Δ|≤10 | pass |
| auto_wow_holds_1 | steady | auto_level_delta_db | 0.00 | -0.02 | -0.02 | |Δ|≤1 | pass |
| auto_wow_holds_1 | steady | level_span_db | 1.36 | 1.47 | 0.10 | |Δ|≤1 | pass |
| auto_wow_0_0.1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_0_0.1 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_0_0.1 | static (1025 окон) | static_med_cents | 0.00 | 1201.25 | 1201.25 | ≤2 (info) |  |
| auto_wow_0_0.1 | static | static_p95_cents | 0.00 | 1201.61 | 1201.61 | ≤3 (info) |  |
| auto_wow_0_0.1 | motion (16 окон) | motion_med_cents | 0.00 | 1177.64 | 1177.64 | ≤15 (info) |  |
| auto_wow_0_0.1 | motion | motion_p95_cents | 0.00 | 2200.05 | 2200.05 | info |  |
| auto_wow_0_0.1 | motion | lag_ms | 0.00 | -1.05 | -1.05 | |Δ|≤10 (info) |  |
| auto_wow_0_0.1 | steady | auto_level_delta_db | 0.00 | -0.02 | -0.02 | |Δ|≤1 (info) |  |
| auto_wow_0_0.1 | steady | level_span_db | 1.31 | 1.47 | 0.15 | |Δ|≤1 (info) |  |
| auto_wow_0_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_0_0.5 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_0_0.5 | static (991 окон) | static_med_cents | 0.00 | 1201.25 | 1201.25 | ≤2 (info) |  |
| auto_wow_0_0.5 | static | static_p95_cents | 0.00 | 1201.61 | 1201.61 | ≤3 (info) |  |
| auto_wow_0_0.5 | motion (53 окон) | motion_med_cents | 0.00 | 951.05 | 951.05 | ≤15 (info) |  |
| auto_wow_0_0.5 | motion | motion_p95_cents | 0.00 | 2239.67 | 2239.67 | info |  |
| auto_wow_0_0.5 | motion | lag_ms | 0.00 | -1.26 | -1.26 | |Δ|≤10 (info) |  |
| auto_wow_0_0.5 | steady | auto_level_delta_db | 0.00 | -0.02 | -0.02 | |Δ|≤1 (info) |  |
| auto_wow_0_0.5 | steady | level_span_db | 1.13 | 3.26 | 2.13 | |Δ|≤1 (info) |  |
| auto_wow_0_2 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_0_2 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_0_2 | static (838 окон) | static_med_cents | 0.00 | 1201.25 | 1201.25 | ≤2 (info) |  |
| auto_wow_0_2 | static | static_p95_cents | 0.00 | 1201.61 | 1201.61 | ≤3 (info) |  |
| auto_wow_0_2 | motion (204 окон) | motion_med_cents | 0.00 | 919.46 | 919.46 | ≤15 (info) |  |
| auto_wow_0_2 | motion | motion_p95_cents | 0.00 | 2213.43 | 2213.43 | info |  |
| auto_wow_0_2 | motion | lag_ms | 0.00 | -0.93 | -0.93 | |Δ|≤10 (info) |  |
| auto_wow_0_2 | steady | auto_level_delta_db | 0.00 | -0.02 | -0.02 | |Δ|≤1 (info) |  |
| auto_wow_0_2 | steady | level_span_db | 1.33 | 3.25 | 1.91 | |Δ|≤1 (info) |  |
| auto_wow_0_8 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_0_8 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_0_8 | static (245 окон) | static_med_cents | 0.00 | 1201.26 | 1201.26 | ≤2 (info) |  |
| auto_wow_0_8 | static | static_p95_cents | 0.00 | 1201.61 | 1201.61 | ≤3 (info) |  |
| auto_wow_0_8 | motion (782 окон) | motion_med_cents | 0.00 | 893.96 | 893.96 | ≤15 (info) |  |
| auto_wow_0_8 | motion | motion_p95_cents | 0.00 | 2219.08 | 2219.08 | info |  |
| auto_wow_0_8 | motion | lag_ms | 0.00 | -0.40 | -0.40 | |Δ|≤10 (info) |  |
| auto_wow_0_8 | steady | auto_level_delta_db | 0.00 | -0.02 | -0.02 | |Δ|≤1 (info) |  |
| auto_wow_0_8 | steady | level_span_db | 0.63 | 1.50 | 0.87 | |Δ|≤1 (info) |  |
| auto_wow_holds_0 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_holds_0 | L | level_delta_db | -21.70 | -21.72 | -0.02 | info |  |
| auto_wow_holds_0 | static (808 окон) | static_med_cents | 0.00 | 1201.25 | 1201.25 | ≤2 (info) |  |
| auto_wow_holds_0 | static | static_p95_cents | 0.00 | 2400.10 | 2400.10 | ≤3 (info) |  |
| auto_wow_holds_0 | motion (21 окон) | motion_med_cents | 0.00 | 1166.56 | 1166.56 | ≤15 (info) |  |
| auto_wow_holds_0 | motion | motion_p95_cents | 0.00 | 2330.09 | 2330.09 | info |  |
| auto_wow_holds_0 | motion | lag_ms | 0.00 | -0.38 | -0.38 | |Δ|≤10 (info) |  |
| auto_wow_holds_0 | steady | auto_level_delta_db | 0.00 | -0.02 | -0.02 | |Δ|≤1 (info) |  |
| auto_wow_holds_0 | steady | level_span_db | 1.08 | 3.24 | 2.16 | |Δ|≤1 (info) |  |
| auto_wow_1_0.1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_1_0.1 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_1_0.1 | static (1030 окон) | static_med_cents | 0.00 | 0.00 | 0.00 | ≤2 | pass |
| auto_wow_1_0.1 | static | static_p95_cents | 0.00 | 0.00 | 0.00 | ≤3 | pass |
| auto_wow_1_0.1 | motion (15 окон) | motion_med_cents | 0.00 | 13.66 | 13.66 | ≤15 (info) |  |
| auto_wow_1_0.1 | motion | motion_p95_cents | 0.00 | 102.10 | 102.10 | info |  |
| auto_wow_1_0.1 | motion | lag_ms | 0.00 | 1.99 | 1.99 | |Δ|≤10 | pass |
| auto_wow_1_0.1 | steady | auto_level_delta_db | 0.00 | -0.01 | -0.01 | |Δ|≤1 | pass |
| auto_wow_1_0.1 | steady | level_span_db | 1.36 | 1.47 | 0.10 | |Δ|≤1 | pass |
| auto_wow_1_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_1_0.5 | L | level_delta_db | -21.58 | -21.59 | -0.02 | info |  |
| auto_wow_1_0.5 | static (992 окон) | static_med_cents | 0.00 | 0.00 | 0.00 | ≤2 | pass |
| auto_wow_1_0.5 | static | static_p95_cents | 0.00 | 0.00 | 0.00 | ≤3 | pass |
| auto_wow_1_0.5 | motion (53 окон) | motion_med_cents | 0.00 | 5.20 | 5.20 | ≤15 | pass |
| auto_wow_1_0.5 | motion | motion_p95_cents | 0.00 | 8.96 | 8.96 | info |  |
| auto_wow_1_0.5 | motion | lag_ms | 0.00 | 2.41 | 2.41 | |Δ|≤10 | pass |
| auto_wow_1_0.5 | steady | auto_level_delta_db | 0.00 | -0.02 | -0.02 | |Δ|≤1 | pass |
| auto_wow_1_0.5 | steady | level_span_db | 1.48 | 1.47 | -0.01 | |Δ|≤1 | pass |
| auto_wow_1_2 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_1_2 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_1_2 | static (842 окон) | static_med_cents | 0.00 | 0.00 | 0.00 | ≤2 | pass |
| auto_wow_1_2 | static | static_p95_cents | 0.00 | 0.00 | 0.00 | ≤3 | pass |
| auto_wow_1_2 | motion (203 окон) | motion_med_cents | 0.00 | 1.34 | 1.34 | ≤15 | pass |
| auto_wow_1_2 | motion | motion_p95_cents | 0.00 | 3.51 | 3.51 | info |  |
| auto_wow_1_2 | motion | lag_ms | 0.00 | 2.40 | 2.40 | |Δ|≤10 | pass |
| auto_wow_1_2 | steady | auto_level_delta_db | 0.00 | -0.01 | -0.01 | |Δ|≤1 | pass |
| auto_wow_1_2 | steady | level_span_db | 1.36 | 1.47 | 0.10 | |Δ|≤1 | pass |
| auto_wow_1_8 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_1_8 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_1_8 | static (246 окон) | static_med_cents | 0.00 | 0.00 | 0.00 | ≤2 | pass |
| auto_wow_1_8 | static | static_p95_cents | 0.00 | 0.00 | 0.00 | ≤3 | pass |
| auto_wow_1_8 | motion (697 окон) | motion_med_cents | 0.00 | 1.40 | 1.40 | ≤15 | pass |
| auto_wow_1_8 | motion | motion_p95_cents | 0.00 | 3.27 | 3.27 | info |  |
| auto_wow_1_8 | motion | lag_ms | 0.00 | 2.78 | 2.78 | |Δ|≤10 | pass |
| auto_wow_1_8 | steady | auto_level_delta_db | 0.00 | -0.02 | -0.02 | |Δ|≤1 | pass |
| auto_wow_1_8 | steady | level_span_db | 1.36 | 1.47 | 0.10 | |Δ|≤1 | pass |
| auto_wow_2_0.1 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_2_0.1 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_2_0.1 | static (1030 окон) | static_med_cents | 0.00 | 0.00 | 0.00 | ≤2 | pass |
| auto_wow_2_0.1 | static | static_p95_cents | 0.00 | 0.00 | 0.00 | ≤3 | pass |
| auto_wow_2_0.1 | motion (15 окон) | motion_med_cents | 0.00 | 52.68 | 52.68 | ≤15 (info) |  |
| auto_wow_2_0.1 | motion | motion_p95_cents | 0.00 | 276.67 | 276.67 | info |  |
| auto_wow_2_0.1 | motion | lag_ms | 0.00 | 4.94 | 4.94 | |Δ|≤10 | pass |
| auto_wow_2_0.1 | steady | auto_level_delta_db | 0.00 | -0.00 | -0.00 | |Δ|≤1 | pass |
| auto_wow_2_0.1 | steady | level_span_db | 1.36 | 1.47 | 0.10 | |Δ|≤1 | pass |
| auto_wow_2_0.5 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_2_0.5 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_2_0.5 | static (991 окон) | static_med_cents | 0.00 | 0.00 | 0.00 | ≤2 | pass |
| auto_wow_2_0.5 | static | static_p95_cents | 0.00 | 0.00 | 0.00 | ≤3 | pass |
| auto_wow_2_0.5 | motion (54 окон) | motion_med_cents | 0.00 | 9.84 | 9.84 | ≤15 | pass |
| auto_wow_2_0.5 | motion | motion_p95_cents | 0.00 | 27.54 | 27.54 | info |  |
| auto_wow_2_0.5 | motion | lag_ms | 0.00 | 2.17 | 2.17 | |Δ|≤10 | pass |
| auto_wow_2_0.5 | steady | auto_level_delta_db | 0.00 | -0.01 | -0.01 | |Δ|≤1 | pass |
| auto_wow_2_0.5 | steady | level_span_db | 1.36 | 1.47 | 0.10 | |Δ|≤1 | pass |
| auto_wow_2_2 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_2_2 | L | level_delta_db | -21.57 | -21.59 | -0.02 | info |  |
| auto_wow_2_2 | static (842 окон) | static_med_cents | 0.00 | 0.00 | 0.00 | ≤2 | pass |
| auto_wow_2_2 | static | static_p95_cents | 0.00 | 0.00 | 0.00 | ≤3 | pass |
| auto_wow_2_2 | motion (203 окон) | motion_med_cents | 0.00 | 2.49 | 2.49 | ≤15 | pass |
| auto_wow_2_2 | motion | motion_p95_cents | 0.00 | 6.68 | 6.68 | info |  |
| auto_wow_2_2 | motion | lag_ms | 0.00 | 2.36 | 2.36 | |Δ|≤10 | pass |
| auto_wow_2_2 | steady | auto_level_delta_db | 0.00 | -0.01 | -0.01 | |Δ|≤1 | pass |
| auto_wow_2_2 | steady | level_span_db | 1.36 | 1.47 | 0.10 | |Δ|≤1 | pass |
| auto_wow_2_8 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_2_8 | L | level_delta_db | -21.58 | -21.59 | -0.02 | info |  |
| auto_wow_2_8 | static (246 окон) | static_med_cents | 0.00 | 0.00 | 0.00 | ≤2 | pass |
| auto_wow_2_8 | static | static_p95_cents | 0.00 | 0.00 | 0.00 | ≤3 | pass |
| auto_wow_2_8 | motion (789 окон) | motion_med_cents | 0.00 | 2.34 | 2.34 | ≤15 | pass |
| auto_wow_2_8 | motion | motion_p95_cents | 0.00 | 6.19 | 6.19 | info |  |
| auto_wow_2_8 | motion | lag_ms | 0.00 | 2.90 | 2.90 | |Δ|≤10 | pass |
| auto_wow_2_8 | steady | auto_level_delta_db | 0.00 | -0.01 | -0.01 | |Δ|≤1 | pass |
| auto_wow_2_8 | steady | level_span_db | 1.40 | 1.47 | 0.07 | |Δ|≤1 | pass |
| auto_wow_holds_2 | LR | nonfinite | 0.00 | 0.00 | 0.00 | ≤0 | pass |
| auto_wow_holds_2 | L | level_delta_db | -21.70 | -21.72 | -0.02 | info |  |
| auto_wow_holds_2 | static (813 окон) | static_med_cents | 0.00 | 0.06 | 0.06 | ≤2 | pass |
| auto_wow_holds_2 | static | static_p95_cents | 0.00 | 0.37 | 0.37 | ≤3 | pass |
| auto_wow_holds_2 | motion (16 окон) | motion_med_cents | 0.00 | 8.72 | 8.72 | ≤15 | pass |
| auto_wow_holds_2 | motion | motion_p95_cents | 0.00 | 594.71 | 594.71 | info |  |
| auto_wow_holds_2 | motion | lag_ms | 0.00 | 2.32 | 2.32 | |Δ|≤10 | pass |
| auto_wow_holds_2 | steady | auto_level_delta_db | 0.00 | -0.01 | -0.01 | |Δ|≤1 | pass |
| auto_wow_holds_2 | steady | level_span_db | 1.36 | 1.47 | 0.10 | |Δ|≤1 | pass |

## Непройденные точки (0)

Нет.

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
