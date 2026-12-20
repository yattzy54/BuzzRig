# Регрессия TransposeTrem — tc03-hq-TransposeTrem

Запуск 20261220-155534, backend `plugin`, бинарник `build/buzzrig_render` (SHA-256 `373d27fa5f41c21a…`).
Кейсов: 24 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | trem_notes_real | 4221.00 | 4221.00 | — | info |  |
| plugin | trem_dropouts_pct_real | 0.64 | 0.00 | — | info |  |
| plugin | trem_extra_attacks_pct_real | 59.11 | 15.14 | — | info |  |
| plugin | trem_tail_db_max_real | — | — | — | info |  |
| plugin | trem_notes_syn | — | 792.00 | — | info |  |
| plugin | trem_dropouts_pct_syn | — | 1.01 | — | info |  |
| plugin | trem_extra_attacks_pct_syn | — | 16.67 | — | info |  |
| plugin | trem_tail_db_max_syn | — | -10.52 | — | info |  |
| plugin | failed_points | 0.00 | 29.00 | 29.00 | 0 из 114 | FAIL |

## Тремоло по кейсам

| Режим | Кейс | серий / нот | провалы эт./канд., % нот | потерянные атаки эт./канд., % | лишние атаки эт./канд., % | разброс нот p90 эт./канд., dB | уровень серии эт./канд., dB | хвост после стопа эт./канд., dB |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| plugin | tr_m12_A02 | 10 / 153 | 0.65 / 0.00 | 28.76 / 64.71 | 48.37 / 18.95 | 2.33 / 1.44 | -0.06 / -0.01 | — / — |
| plugin | tr_m05_A02 | 10 / 153 | 0.00 / 0.00 | 21.57 / 71.90 | 65.36 / 14.38 | 1.79 / 2.20 | -0.08 / 0.10 | — / — |
| plugin | tr_p07_A02 | 10 / 153 | 0.00 / 0.00 | 50.33 / 83.66 | 33.99 / 8.50 | 1.57 / 1.72 | -0.17 / 0.34 | — / — |
| plugin | tr_m12_A03 | 49 / 1254 | 1.75 / 0.00 | 25.52 / 66.11 | 52.31 / 18.74 | 3.07 / 2.62 | -0.08 / 0.04 | — / — |
| plugin | tr_m05_A03 | 49 / 1254 | 0.24 / 0.00 | 11.00 / 65.47 | 68.42 / 17.62 | 1.96 / 1.76 | -0.08 / 0.04 | — / — |
| plugin | tr_p07_A03 | 49 / 1254 | 0.08 / 0.00 | 25.84 / 75.28 | 60.21 / 9.49 | 1.84 / 2.67 | -0.16 / 0.15 | — / — |
| plugin | trem_syn_ioi50_tau40_-12 | 3 / 60 | — / 1.67 | — / 0.00 | — / 13.33 | — / 1.47 | — / 0.06 | — / -13.03 |
| plugin | trem_syn_ioi50_tau40_-05 | 3 / 60 | — / 0.00 | — / 8.33 | — / 1.67 | — / 1.45 | — / 0.14 | — / -16.61 |
| plugin | trem_syn_ioi50_tau40_+07 | 3 / 60 | — / 0.00 | — / 23.33 | — / 3.33 | — / 1.19 | — / 0.08 | — / -15.73 |
| plugin | trem_syn_ioi50_tau250_-12 | 3 / 60 | — / 1.67 | — / 6.67 | — / 8.33 | — / 1.38 | — / -0.07 | — / -12.87 |
| plugin | trem_syn_ioi50_tau250_-05 | 3 / 60 | — / 0.00 | — / 50.00 | — / 8.33 | — / 1.07 | — / -0.17 | — / -15.03 |
| plugin | trem_syn_ioi50_tau250_+07 | 3 / 60 | — / 0.00 | — / 63.33 | — / 1.67 | — / 0.74 | — / -0.07 | — / -15.25 |
| plugin | trem_syn_ioi70_tau40_-12 | 3 / 42 | — / 4.76 | — / 9.52 | — / 30.95 | — / 1.14 | — / 0.08 | — / -23.52 |
| plugin | trem_syn_ioi70_tau40_-05 | 3 / 42 | — / 0.00 | — / 7.14 | — / 7.14 | — / 1.11 | — / 0.14 | — / -16.33 |
| plugin | trem_syn_ioi70_tau40_+07 | 3 / 42 | — / 0.00 | — / 0.00 | — / 19.05 | — / 0.78 | — / 0.30 | — / -17.29 |
| plugin | trem_syn_ioi70_tau250_-12 | 3 / 42 | — / 0.00 | — / 61.90 | — / 69.05 | — / 0.97 | — / -0.18 | — / -11.77 |
| plugin | trem_syn_ioi70_tau250_-05 | 3 / 42 | — / 2.38 | — / 21.43 | — / 2.38 | — / 0.98 | — / -0.13 | — / -11.31 |
| plugin | trem_syn_ioi70_tau250_+07 | 3 / 42 | — / 0.00 | — / 40.48 | — / 4.76 | — / 0.69 | — / 0.00 | — / -10.52 |
| plugin | trem_syn_ioi100_tau40_-12 | 3 / 30 | — / 10.00 | — / 3.33 | — / 66.67 | — / 1.44 | — / 0.22 | — / -24.34 |
| plugin | trem_syn_ioi100_tau40_-05 | 3 / 30 | — / 0.00 | — / 0.00 | — / 13.33 | — / 0.87 | — / 0.53 | — / -21.20 |
| plugin | trem_syn_ioi100_tau40_+07 | 3 / 30 | — / 0.00 | — / 0.00 | — / 30.00 | — / 0.55 | — / -0.09 | — / -20.92 |
| plugin | trem_syn_ioi100_tau250_-12 | 3 / 30 | — / 0.00 | — / 0.00 | — / 36.67 | — / 0.58 | — / 0.01 | — / -18.50 |
| plugin | trem_syn_ioi100_tau250_-05 | 3 / 30 | — / 0.00 | — / 0.00 | — / 20.00 | — / 0.71 | — / -0.11 | — / -12.75 |
| plugin | trem_syn_ioi100_tau250_+07 | 3 / 30 | — / 0.00 | — / 33.33 | — / 13.33 | — / 0.47 | — / -0.07 | — / -19.74 |

## Непройденные точки (29)

| Кейс | Режим | Formant | Точка | Метрика | Эталон | Кандидат | Δ | Допуск |
|---|---|---:|---|---|---:|---:|---:|---|
| trem_syn_ioi50_tau40_-12 | plugin |  | case | trem_dropouts_pct | — | 1.67 | — | ≤0 |
| trem_syn_ioi50_tau250_-12 | plugin |  | case | trem_dropouts_pct | — | 1.67 | — | ≤0 |
| trem_syn_ioi70_tau40_-12 | plugin |  | case | trem_dropouts_pct | — | 4.76 | — | ≤0 |
| trem_syn_ioi70_tau250_-05 | plugin |  | case | trem_dropouts_pct | — | 2.38 | — | ≤0 |
| trem_syn_ioi100_tau40_-12 | plugin |  | case | trem_dropouts_pct | — | 10.00 | — | ≤0 |
| trem_syn_ioi70_tau40_-12 | plugin |  | case | trem_extra_attacks_pct | — | 30.95 | — | ≤20 |
| trem_syn_ioi70_tau250_-12 | plugin |  | case | trem_extra_attacks_pct | — | 69.05 | — | ≤20 |
| trem_syn_ioi100_tau40_-12 | plugin |  | case | trem_extra_attacks_pct | — | 66.67 | — | ≤20 |
| trem_syn_ioi100_tau40_+07 | plugin |  | case | trem_extra_attacks_pct | — | 30.00 | — | ≤20 |
| trem_syn_ioi100_tau250_-12 | plugin |  | case | trem_extra_attacks_pct | — | 36.67 | — | ≤20 |
| tr_p07_A03 | plugin |  | case | trem_note_spread_db | 1.84 | 2.67 | 0.82 | Δ≤0.5 |
| trem_syn_ioi50_tau40_-12 | plugin |  | case | trem_tail_db | — | -13.03 | — | ≤-40 |
| trem_syn_ioi50_tau40_-05 | plugin |  | case | trem_tail_db | — | -16.61 | — | ≤-40 |
| trem_syn_ioi50_tau40_+07 | plugin |  | case | trem_tail_db | — | -15.73 | — | ≤-40 |
| trem_syn_ioi50_tau250_-12 | plugin |  | case | trem_tail_db | — | -12.87 | — | ≤-40 |
| trem_syn_ioi50_tau250_-05 | plugin |  | case | trem_tail_db | — | -15.03 | — | ≤-40 |
| trem_syn_ioi50_tau250_+07 | plugin |  | case | trem_tail_db | — | -15.25 | — | ≤-40 |
| trem_syn_ioi70_tau40_-12 | plugin |  | case | trem_tail_db | — | -23.52 | — | ≤-40 |
| trem_syn_ioi70_tau40_-05 | plugin |  | case | trem_tail_db | — | -16.33 | — | ≤-40 |
| trem_syn_ioi70_tau40_+07 | plugin |  | case | trem_tail_db | — | -17.29 | — | ≤-40 |
| trem_syn_ioi70_tau250_-12 | plugin |  | case | trem_tail_db | — | -11.77 | — | ≤-40 |
| trem_syn_ioi70_tau250_-05 | plugin |  | case | trem_tail_db | — | -11.31 | — | ≤-40 |
| trem_syn_ioi70_tau250_+07 | plugin |  | case | trem_tail_db | — | -10.52 | — | ≤-40 |
| trem_syn_ioi100_tau40_-12 | plugin |  | case | trem_tail_db | — | -24.34 | — | ≤-40 |
| trem_syn_ioi100_tau40_-05 | plugin |  | case | trem_tail_db | — | -21.20 | — | ≤-40 |
| trem_syn_ioi100_tau40_+07 | plugin |  | case | trem_tail_db | — | -20.92 | — | ≤-40 |
| trem_syn_ioi100_tau250_-12 | plugin |  | case | trem_tail_db | — | -18.50 | — | ≤-40 |
| trem_syn_ioi100_tau250_-05 | plugin |  | case | trem_tail_db | — | -12.75 | — | ≤-40 |
| trem_syn_ioi100_tau250_+07 | plugin |  | case | trem_tail_db | — | -19.74 | — | ≤-40 |

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
