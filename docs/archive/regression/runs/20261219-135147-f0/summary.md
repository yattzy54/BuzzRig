# Регрессия Transpose — f0

Запуск 20261219-135147, backend `pitch`, бинарник `build/pitch_cli` (SHA-256 `e78f9ae16618487e…`).
Кейсов: 25 (^tr_[+-]\d\d$), варианты: tight/f0/chug0, balanced/f0/chug0, ultra/f0/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Сводка по группам

| Режим | Formant | Chug | мед. \|ΔRMS\| 82–3520, dB | макс. \|ΔRMS\| 82–3520 | макс. \|ΔRMS\| все | макс. \|cent\| все (эталон) | макс. \|cent\| 41–73 (эталон) | мед. Δresidual, dB | Итог |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| tight | 0 | 0 | 0.05 | 1.07 | 5.46 | 54.96 (2.54) | 54.96 (2.54) | 4.03 | FAIL |
| balanced | 0 | 0 | 0.03 | 0.83 | 6.38 | 25.87 (2.54) | 25.87 (2.54) | 1.84 | FAIL |
| ultra | 0 | 0 | 0.03 | 0.71 | 5.49 | 0.38 (2.54) | 0.38 (2.54) | 0.39 | PASS |

## Непройденные точки (50)

| Кейс | Режим | Formant | Точка | Метрика | Эталон | Кандидат | Δ | Допуск |
|---|---|---:|---|---|---:|---:|---:|---|
| tr_+01 | balanced | 0 | 41.2Hz | pitch_cents | -0.20 | -25.87 | 25.66 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+06 | balanced | 0 | 41.2Hz | pitch_cents | 0.08 | -24.57 | 24.49 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-01 | balanced | 0 | 41.2Hz | pitch_cents | 0.22 | -24.68 | 24.46 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+04 | balanced | 0 | 41.2Hz | pitch_cents | 0.13 | -24.57 | 24.44 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+11 | balanced | 0 | 41.2Hz | pitch_cents | 0.17 | -24.60 | 24.43 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-03 | balanced | 0 | 41.2Hz | pitch_cents | 0.66 | -25.03 | 24.37 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+10 | balanced | 0 | 41.2Hz | pitch_cents | 0.23 | -24.53 | 24.30 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+12 | balanced | 0 | 41.2Hz | pitch_cents | -0.18 | -24.47 | 24.29 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+03 | balanced | 0 | 41.2Hz | pitch_cents | -0.25 | -24.52 | 24.27 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+05 | balanced | 0 | 41.2Hz | pitch_cents | 0.17 | -24.39 | 24.22 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+09 | balanced | 0 | 41.2Hz | pitch_cents | 0.29 | -24.35 | 24.05 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-05 | balanced | 0 | 41.2Hz | pitch_cents | 1.17 | -25.19 | 24.02 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+07 | balanced | 0 | 41.2Hz | pitch_cents | 0.38 | -24.38 | 24.00 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-06 | balanced | 0 | 41.2Hz | pitch_cents | 0.77 | -24.72 | 23.95 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+08 | balanced | 0 | 41.2Hz | pitch_cents | 0.51 | -24.42 | 23.91 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-04 | balanced | 0 | 41.2Hz | pitch_cents | 0.49 | -24.40 | 23.90 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+02 | balanced | 0 | 41.2Hz | pitch_cents | 0.59 | -24.40 | 23.81 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-08 | balanced | 0 | 41.2Hz | pitch_cents | 1.41 | -24.92 | 23.51 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-10 | balanced | 0 | 41.2Hz | pitch_cents | 1.43 | -24.85 | 23.42 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-02 | balanced | 0 | 41.2Hz | pitch_cents | 0.47 | -23.87 | 23.41 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-07 | balanced | 0 | 41.2Hz | pitch_cents | 1.14 | -24.53 | 23.39 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-12 | balanced | 0 | 41.2Hz | pitch_cents | 2.54 | -25.75 | 23.20 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-09 | balanced | 0 | 41.2Hz | pitch_cents | 1.88 | -24.94 | 23.06 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-11 | balanced | 0 | 41.2Hz | pitch_cents | 1.73 | -24.43 | 22.70 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+08 | tight | 0 | 41.2Hz | pitch_cents | 0.51 | -54.41 | 53.89 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+05 | tight | 0 | 41.2Hz | pitch_cents | 0.17 | -54.05 | 53.88 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-04 | tight | 0 | 41.2Hz | pitch_cents | 0.49 | -54.23 | 53.74 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+07 | tight | 0 | 41.2Hz | pitch_cents | 0.38 | -54.09 | 53.71 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-01 | tight | 0 | 41.2Hz | pitch_cents | 0.22 | -53.91 | 53.69 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+09 | tight | 0 | 41.2Hz | pitch_cents | 0.29 | -53.96 | 53.67 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+06 | tight | 0 | 41.2Hz | pitch_cents | 0.08 | -53.75 | 53.67 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+11 | tight | 0 | 41.2Hz | pitch_cents | 0.17 | -53.83 | 53.66 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+03 | tight | 0 | 41.2Hz | pitch_cents | -0.25 | -53.90 | 53.66 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+12 | tight | 0 | 41.2Hz | pitch_cents | -0.18 | -53.79 | 53.61 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-02 | tight | 0 | 41.2Hz | pitch_cents | 0.47 | -54.04 | 53.57 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+04 | tight | 0 | 41.2Hz | pitch_cents | 0.13 | -53.70 | 53.56 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-10 | tight | 0 | 41.2Hz | pitch_cents | 1.43 | -54.96 | 53.53 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+01 | tight | 0 | 41.2Hz | pitch_cents | -0.20 | -53.71 | 53.50 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+10 | tight | 0 | 41.2Hz | pitch_cents | 0.23 | -53.72 | 53.48 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-06 | tight | 0 | 41.2Hz | pitch_cents | 0.77 | -54.00 | 53.24 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-03 | tight | 0 | 41.2Hz | pitch_cents | 0.66 | -53.71 | 53.05 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-05 | tight | 0 | 41.2Hz | pitch_cents | 1.17 | -53.98 | 52.82 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_+02 | tight | 0 | 41.2Hz | pitch_cents | 0.59 | -53.29 | 52.70 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-08 | tight | 0 | 41.2Hz | pitch_cents | 1.41 | -53.78 | 52.37 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-07 | tight | 0 | 41.2Hz | pitch_cents | 1.14 | -53.42 | 52.28 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-11 | tight | 0 | 41.2Hz | pitch_cents | 1.73 | -53.87 | 52.15 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-09 | tight | 0 | 41.2Hz | pitch_cents | 1.88 | -52.74 | 50.86 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-12 | tight | 0 | 41.2Hz | pitch_cents | 2.54 | -53.26 | 50.72 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-12 | tight | 0 | 82.41Hz | rms_db | -20.98 | -22.06 | -1.07 | |Δ|≤1 [82–3520 Hz] |
| tr_-11 | tight | 0 | 82.41Hz | rms_db | -21.00 | -22.00 | -1.01 | |Δ|≤1 [82–3520 Hz] |

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
