# Регрессия TransposeTrem — pitch-final-hq-transposetrem

Запуск 20261220-121030, backend `plugin`, бинарник `/private/tmp/claude-501/s/724825147025/scratchpad/bin2/buzzrig_render` (SHA-256 `af256cb23ec3c169…`).
Кейсов: 24 (.*), варианты: plugin/f/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Агрегаты по группам

| Режим | Метрика | Эталон | Кандидат | Δ | Допуск | Итог |
|---|---|---:|---:|---:|---|---|
| plugin | trem_notes_real | 4221.00 | 4221.00 | — | info |  |
| plugin | trem_dropouts_pct_real | 0.64 | 0.00 | — | info |  |
| plugin | trem_extra_attacks_pct_real | 59.11 | 15.04 | — | info |  |
| plugin | trem_tail_db_max_real | — | — | — | info |  |
| plugin | trem_notes_syn | — | 792.00 | — | info |  |
| plugin | trem_dropouts_pct_syn | — | 1.26 | — | info |  |
| plugin | trem_extra_attacks_pct_syn | — | 17.30 | — | info |  |
| plugin | trem_tail_db_max_syn | — | -10.62 | — | info |  |
| plugin | failed_points | 0.00 | 31.00 | 31.00 | 0 из 114 | FAIL |

## Тремоло по кейсам

| Режим | Кейс | серий / нот | провалы эт./канд., % нот | потерянные атаки эт./канд., % | лишние атаки эт./канд., % | разброс нот p90 эт./канд., dB | уровень серии эт./канд., dB | хвост после стопа эт./канд., dB |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| plugin | tr_m12_A02 | 10 / 153 | 0.65 / 0.00 | 28.76 / 65.36 | 48.37 / 18.95 | 2.33 / 1.42 | -0.06 / -0.01 | — / — |
| plugin | tr_m05_A02 | 10 / 153 | 0.00 / 0.00 | 21.57 / 73.20 | 65.36 / 15.69 | 1.79 / 2.15 | -0.08 / 0.06 | — / — |
| plugin | tr_p07_A02 | 10 / 153 | 0.00 / 0.00 | 50.33 / 83.01 | 33.99 / 8.50 | 1.57 / 1.73 | -0.17 / 0.33 | — / — |
| plugin | tr_m12_A03 | 49 / 1254 | 1.75 / 0.00 | 25.52 / 65.63 | 52.31 / 18.34 | 3.07 / 2.45 | -0.08 / -0.05 | — / — |
| plugin | tr_m05_A03 | 49 / 1254 | 0.24 / 0.00 | 11.00 / 66.03 | 68.42 / 17.94 | 1.96 / 1.71 | -0.08 / 0.02 | — / — |
| plugin | tr_p07_A03 | 49 / 1254 | 0.08 / 0.00 | 25.84 / 75.04 | 60.21 / 9.09 | 1.84 / 2.56 | -0.16 / 0.15 | — / — |
| plugin | trem_syn_ioi50_tau40_-12 | 3 / 60 | — / 5.00 | — / 0.00 | — / 13.33 | — / 1.58 | — / -0.20 | — / -12.98 |
| plugin | trem_syn_ioi50_tau40_-05 | 3 / 60 | — / 0.00 | — / 8.33 | — / 1.67 | — / 1.47 | — / 0.03 | — / -16.64 |
| plugin | trem_syn_ioi50_tau40_+07 | 3 / 60 | — / 0.00 | — / 23.33 | — / 3.33 | — / 1.10 | — / 0.06 | — / -15.76 |
| plugin | trem_syn_ioi50_tau250_-12 | 3 / 60 | — / 1.67 | — / 6.67 | — / 8.33 | — / 1.37 | — / -0.31 | — / -12.89 |
| plugin | trem_syn_ioi50_tau250_-05 | 3 / 60 | — / 1.67 | — / 50.00 | — / 8.33 | — / 1.13 | — / -0.32 | — / -15.22 |
| plugin | trem_syn_ioi50_tau250_+07 | 3 / 60 | — / 0.00 | — / 63.33 | — / 1.67 | — / 0.72 | — / -0.11 | — / -15.64 |
| plugin | trem_syn_ioi70_tau40_-12 | 3 / 42 | — / 0.00 | — / 9.52 | — / 33.33 | — / 1.18 | — / 0.02 | — / -23.11 |
| plugin | trem_syn_ioi70_tau40_-05 | 3 / 42 | — / 0.00 | — / 2.38 | — / 4.76 | — / 1.10 | — / 0.05 | — / -16.20 |
| plugin | trem_syn_ioi70_tau40_+07 | 3 / 42 | — / 0.00 | — / 0.00 | — / 19.05 | — / 0.78 | — / 0.27 | — / -17.31 |
| plugin | trem_syn_ioi70_tau250_-12 | 3 / 42 | — / 2.38 | — / 73.81 | — / 80.95 | — / 1.09 | — / -0.53 | — / -11.63 |
| plugin | trem_syn_ioi70_tau250_-05 | 3 / 42 | — / 2.38 | — / 21.43 | — / 2.38 | — / 1.12 | — / -0.15 | — / -11.00 |
| plugin | trem_syn_ioi70_tau250_+07 | 3 / 42 | — / 0.00 | — / 40.48 | — / 4.76 | — / 0.72 | — / -0.03 | — / -10.62 |
| plugin | trem_syn_ioi100_tau40_-12 | 3 / 30 | — / 6.67 | — / 3.33 | — / 66.67 | — / 0.98 | — / -0.19 | — / -24.45 |
| plugin | trem_syn_ioi100_tau40_-05 | 3 / 30 | — / 0.00 | — / 0.00 | — / 13.33 | — / 0.92 | — / 0.36 | — / -21.34 |
| plugin | trem_syn_ioi100_tau40_+07 | 3 / 30 | — / 0.00 | — / 0.00 | — / 30.00 | — / 0.55 | — / -0.10 | — / -20.67 |
| plugin | trem_syn_ioi100_tau250_-12 | 3 / 30 | — / 0.00 | — / 0.00 | — / 36.67 | — / 0.54 | — / -0.23 | — / -22.64 |
| plugin | trem_syn_ioi100_tau250_-05 | 3 / 30 | — / 3.33 | — / 0.00 | — / 20.00 | — / 0.67 | — / -0.22 | — / -13.62 |
| plugin | trem_syn_ioi100_tau250_+07 | 3 / 30 | — / 0.00 | — / 33.33 | — / 13.33 | — / 0.49 | — / -0.09 | — / -20.04 |

## Непройденные точки (31)

| Кейс | Режим | Formant | Точка | Метрика | Эталон | Кандидат | Δ | Допуск |
|---|---|---:|---|---|---:|---:|---:|---|
| trem_syn_ioi50_tau40_-12 | plugin |  | case | trem_dropouts_pct | — | 5.00 | — | ≤0 |
| trem_syn_ioi50_tau250_-12 | plugin |  | case | trem_dropouts_pct | — | 1.67 | — | ≤0 |
| trem_syn_ioi50_tau250_-05 | plugin |  | case | trem_dropouts_pct | — | 1.67 | — | ≤0 |
| trem_syn_ioi70_tau250_-12 | plugin |  | case | trem_dropouts_pct | — | 2.38 | — | ≤0 |
| trem_syn_ioi70_tau250_-05 | plugin |  | case | trem_dropouts_pct | — | 2.38 | — | ≤0 |
| trem_syn_ioi100_tau40_-12 | plugin |  | case | trem_dropouts_pct | — | 6.67 | — | ≤0 |
| trem_syn_ioi100_tau250_-05 | plugin |  | case | trem_dropouts_pct | — | 3.33 | — | ≤0 |
| trem_syn_ioi70_tau40_-12 | plugin |  | case | trem_extra_attacks_pct | — | 33.33 | — | ≤20 |
| trem_syn_ioi70_tau250_-12 | plugin |  | case | trem_extra_attacks_pct | — | 80.95 | — | ≤20 |
| trem_syn_ioi100_tau40_-12 | plugin |  | case | trem_extra_attacks_pct | — | 66.67 | — | ≤20 |
| trem_syn_ioi100_tau40_+07 | plugin |  | case | trem_extra_attacks_pct | — | 30.00 | — | ≤20 |
| trem_syn_ioi100_tau250_-12 | plugin |  | case | trem_extra_attacks_pct | — | 36.67 | — | ≤20 |
| tr_p07_A03 | plugin |  | case | trem_note_spread_db | 1.84 | 2.56 | 0.72 | Δ≤0.5 |
| trem_syn_ioi50_tau40_-12 | plugin |  | case | trem_tail_db | — | -12.98 | — | ≤-40 |
| trem_syn_ioi50_tau40_-05 | plugin |  | case | trem_tail_db | — | -16.64 | — | ≤-40 |
| trem_syn_ioi50_tau40_+07 | plugin |  | case | trem_tail_db | — | -15.76 | — | ≤-40 |
| trem_syn_ioi50_tau250_-12 | plugin |  | case | trem_tail_db | — | -12.89 | — | ≤-40 |
| trem_syn_ioi50_tau250_-05 | plugin |  | case | trem_tail_db | — | -15.22 | — | ≤-40 |
| trem_syn_ioi50_tau250_+07 | plugin |  | case | trem_tail_db | — | -15.64 | — | ≤-40 |
| trem_syn_ioi70_tau40_-12 | plugin |  | case | trem_tail_db | — | -23.11 | — | ≤-40 |
| trem_syn_ioi70_tau40_-05 | plugin |  | case | trem_tail_db | — | -16.20 | — | ≤-40 |
| trem_syn_ioi70_tau40_+07 | plugin |  | case | trem_tail_db | — | -17.31 | — | ≤-40 |
| trem_syn_ioi70_tau250_-12 | plugin |  | case | trem_tail_db | — | -11.63 | — | ≤-40 |
| trem_syn_ioi70_tau250_-05 | plugin |  | case | trem_tail_db | — | -11.00 | — | ≤-40 |
| trem_syn_ioi70_tau250_+07 | plugin |  | case | trem_tail_db | — | -10.62 | — | ≤-40 |
| trem_syn_ioi100_tau40_-12 | plugin |  | case | trem_tail_db | — | -24.45 | — | ≤-40 |
| trem_syn_ioi100_tau40_-05 | plugin |  | case | trem_tail_db | — | -21.34 | — | ≤-40 |
| trem_syn_ioi100_tau40_+07 | plugin |  | case | trem_tail_db | — | -20.67 | — | ≤-40 |
| trem_syn_ioi100_tau250_-12 | plugin |  | case | trem_tail_db | — | -22.64 | — | ≤-40 |
| trem_syn_ioi100_tau250_-05 | plugin |  | case | trem_tail_db | — | -13.62 | — | ≤-40 |
| trem_syn_ioi100_tau250_+07 | plugin |  | case | trem_tail_db | — | -20.04 | — | ≤-40 |

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
