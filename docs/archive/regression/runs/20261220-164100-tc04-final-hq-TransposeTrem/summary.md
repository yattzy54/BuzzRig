# Регрессия TransposeTrem — tc04-final-hq-TransposeTrem

Запуск 20261220-164100, backend `plugin`, бинарник `build/buzzrig_render` (SHA-256 `e6972e8341cd5759…`).
Кейсов: 24 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | trem_notes_real | 4221.00 | 4221.00 | — | info |  |
| plugin | trem_dropouts_pct_real | 0.64 | 0.00 | — | info |  |
| plugin | trem_extra_attacks_pct_real | 59.11 | 14.81 | — | info |  |
| plugin | trem_tail_db_max_real | — | — | — | info |  |
| plugin | trem_notes_syn | — | 792.00 | — | info |  |
| plugin | trem_dropouts_pct_syn | — | 1.01 | — | info |  |
| plugin | trem_extra_attacks_pct_syn | — | 18.31 | — | info |  |
| plugin | trem_tail_db_max_syn | — | -11.82 | — | info |  |
| plugin | failed_points | 0.00 | 28.00 | 28.00 | 0 из 114 | FAIL |

## Тремоло по кейсам

| Режим | Кейс | серий / нот | провалы эт./канд., % нот | потерянные атаки эт./канд., % | лишние атаки эт./канд., % | разброс нот p90 эт./канд., dB | уровень серии эт./канд., dB | хвост после стопа эт./канд., dB |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| plugin | tr_m12_A02 | 10 / 153 | 0.65 / 0.00 | 28.76 / 66.01 | 48.37 / 16.99 | 2.33 / 1.49 | -0.06 / 0.06 | — / — |
| plugin | tr_m05_A02 | 10 / 153 | 0.00 / 0.00 | 21.57 / 71.24 | 65.36 / 11.76 | 1.79 / 1.88 | -0.08 / 0.14 | — / — |
| plugin | tr_p07_A02 | 10 / 153 | 0.00 / 0.00 | 50.33 / 84.31 | 33.99 / 8.50 | 1.57 / 1.26 | -0.17 / 0.30 | — / — |
| plugin | tr_m12_A03 | 49 / 1254 | 1.75 / 0.00 | 25.52 / 66.11 | 52.31 / 18.42 | 3.07 / 2.33 | -0.08 / 0.08 | — / — |
| plugin | tr_m05_A03 | 49 / 1254 | 0.24 / 0.00 | 11.00 / 66.11 | 68.42 / 17.62 | 1.96 / 1.73 | -0.08 / 0.08 | — / — |
| plugin | tr_p07_A03 | 49 / 1254 | 0.08 / 0.00 | 25.84 / 74.80 | 60.21 / 9.25 | 1.84 / 1.60 | -0.16 / 0.15 | — / — |
| plugin | trem_syn_ioi50_tau40_-12 | 3 / 60 | — / 0.00 | — / 23.33 | — / 35.00 | — / 1.74 | — / 0.09 | — / -12.27 |
| plugin | trem_syn_ioi50_tau40_-05 | 3 / 60 | — / 0.00 | — / 3.33 | — / 1.67 | — / 1.53 | — / 0.11 | — / -17.40 |
| plugin | trem_syn_ioi50_tau40_+07 | 3 / 60 | — / 0.00 | — / 26.67 | — / 1.67 | — / 1.11 | — / 0.11 | — / -15.38 |
| plugin | trem_syn_ioi50_tau250_-12 | 3 / 60 | — / 1.67 | — / 6.67 | — / 8.33 | — / 1.78 | — / -0.08 | — / -12.01 |
| plugin | trem_syn_ioi50_tau250_-05 | 3 / 60 | — / 0.00 | — / 41.67 | — / 8.33 | — / 1.04 | — / -0.09 | — / -15.86 |
| plugin | trem_syn_ioi50_tau250_+07 | 3 / 60 | — / 0.00 | — / 73.33 | — / 1.67 | — / 0.68 | — / -0.05 | — / -16.81 |
| plugin | trem_syn_ioi70_tau40_-12 | 3 / 42 | — / 4.76 | — / 11.90 | — / 40.48 | — / 0.90 | — / 0.03 | — / -23.48 |
| plugin | trem_syn_ioi70_tau40_-05 | 3 / 42 | — / 0.00 | — / 11.90 | — / 14.29 | — / 1.04 | — / 0.11 | — / -16.61 |
| plugin | trem_syn_ioi70_tau40_+07 | 3 / 42 | — / 0.00 | — / 0.00 | — / 9.52 | — / 0.78 | — / 0.22 | — / -18.91 |
| plugin | trem_syn_ioi70_tau250_-12 | 3 / 42 | — / 2.38 | — / 54.76 | — / 66.67 | — / 0.92 | — / -0.19 | — / -11.88 |
| plugin | trem_syn_ioi70_tau250_-05 | 3 / 42 | — / 4.76 | — / 23.81 | — / 4.76 | — / 1.03 | — / -0.03 | — / -11.82 |
| plugin | trem_syn_ioi70_tau250_+07 | 3 / 42 | — / 0.00 | — / 45.24 | — / 4.76 | — / 0.74 | — / 0.02 | — / -12.16 |
| plugin | trem_syn_ioi100_tau40_-12 | 3 / 30 | — / 6.67 | — / 20.00 | — / 93.33 | — / 1.55 | — / 0.16 | — / -25.02 |
| plugin | trem_syn_ioi100_tau40_-05 | 3 / 30 | — / 0.00 | — / 0.00 | — / 13.33 | — / 1.14 | — / 0.28 | — / -21.61 |
| plugin | trem_syn_ioi100_tau40_+07 | 3 / 30 | — / 0.00 | — / 0.00 | — / 16.67 | — / 0.61 | — / 0.01 | — / -22.35 |
| plugin | trem_syn_ioi100_tau250_-12 | 3 / 30 | — / 0.00 | — / 0.00 | — / 26.67 | — / 0.61 | — / 0.05 | — / -17.63 |
| plugin | trem_syn_ioi100_tau250_-05 | 3 / 30 | — / 0.00 | — / 0.00 | — / 16.67 | — / 0.75 | — / -0.07 | — / -14.44 |
| plugin | trem_syn_ioi100_tau250_+07 | 3 / 30 | — / 0.00 | — / 33.33 | — / 6.67 | — / 0.41 | — / -0.00 | — / -20.77 |

## Непройденные точки (28)

| Кейс | Режим | Formant | Точка | Метрика | Эталон | Кандидат | Δ | Допуск |
|---|---|---:|---|---|---:|---:|---:|---|
| trem_syn_ioi50_tau250_-12 | plugin |  | case | trem_dropouts_pct | — | 1.67 | — | ≤0 |
| trem_syn_ioi70_tau40_-12 | plugin |  | case | trem_dropouts_pct | — | 4.76 | — | ≤0 |
| trem_syn_ioi70_tau250_-12 | plugin |  | case | trem_dropouts_pct | — | 2.38 | — | ≤0 |
| trem_syn_ioi70_tau250_-05 | plugin |  | case | trem_dropouts_pct | — | 4.76 | — | ≤0 |
| trem_syn_ioi100_tau40_-12 | plugin |  | case | trem_dropouts_pct | — | 6.67 | — | ≤0 |
| trem_syn_ioi50_tau40_-12 | plugin |  | case | trem_extra_attacks_pct | — | 35.00 | — | ≤20 |
| trem_syn_ioi70_tau40_-12 | plugin |  | case | trem_extra_attacks_pct | — | 40.48 | — | ≤20 |
| trem_syn_ioi70_tau250_-12 | plugin |  | case | trem_extra_attacks_pct | — | 66.67 | — | ≤20 |
| trem_syn_ioi100_tau40_-12 | plugin |  | case | trem_extra_attacks_pct | — | 93.33 | — | ≤20 |
| trem_syn_ioi100_tau250_-12 | plugin |  | case | trem_extra_attacks_pct | — | 26.67 | — | ≤20 |
| trem_syn_ioi50_tau40_-12 | plugin |  | case | trem_tail_db | — | -12.27 | — | ≤-40 |
| trem_syn_ioi50_tau40_-05 | plugin |  | case | trem_tail_db | — | -17.40 | — | ≤-40 |
| trem_syn_ioi50_tau40_+07 | plugin |  | case | trem_tail_db | — | -15.38 | — | ≤-40 |
| trem_syn_ioi50_tau250_-12 | plugin |  | case | trem_tail_db | — | -12.01 | — | ≤-40 |
| trem_syn_ioi50_tau250_-05 | plugin |  | case | trem_tail_db | — | -15.86 | — | ≤-40 |
| trem_syn_ioi50_tau250_+07 | plugin |  | case | trem_tail_db | — | -16.81 | — | ≤-40 |
| trem_syn_ioi70_tau40_-12 | plugin |  | case | trem_tail_db | — | -23.48 | — | ≤-40 |
| trem_syn_ioi70_tau40_-05 | plugin |  | case | trem_tail_db | — | -16.61 | — | ≤-40 |
| trem_syn_ioi70_tau40_+07 | plugin |  | case | trem_tail_db | — | -18.91 | — | ≤-40 |
| trem_syn_ioi70_tau250_-12 | plugin |  | case | trem_tail_db | — | -11.88 | — | ≤-40 |
| trem_syn_ioi70_tau250_-05 | plugin |  | case | trem_tail_db | — | -11.82 | — | ≤-40 |
| trem_syn_ioi70_tau250_+07 | plugin |  | case | trem_tail_db | — | -12.16 | — | ≤-40 |
| trem_syn_ioi100_tau40_-12 | plugin |  | case | trem_tail_db | — | -25.02 | — | ≤-40 |
| trem_syn_ioi100_tau40_-05 | plugin |  | case | trem_tail_db | — | -21.61 | — | ≤-40 |
| trem_syn_ioi100_tau40_+07 | plugin |  | case | trem_tail_db | — | -22.35 | — | ≤-40 |
| trem_syn_ioi100_tau250_-12 | plugin |  | case | trem_tail_db | — | -17.63 | — | ≤-40 |
| trem_syn_ioi100_tau250_-05 | plugin |  | case | trem_tail_db | — | -14.44 | — | ≤-40 |
| trem_syn_ioi100_tau250_+07 | plugin |  | case | trem_tail_db | — | -20.77 | — | ≤-40 |

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
