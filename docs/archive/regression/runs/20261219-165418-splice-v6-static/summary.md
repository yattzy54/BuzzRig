# Регрессия Transpose — splice-v6-static

Запуск 20261219-165418, backend `splice`, бинарник `build/splice_cli` (SHA-256 `5a19e187ab3047b8…`).
Кейсов: 25 (^tr_[+-]\d\d$), варианты: splice/f0/chug0. Эталон: `v2/runs/2026-12-19-v2/raw/reference`.

## Сводка по группам

| Режим | Formant | Chug | мед. \|ΔRMS\| 82–3520, dB | макс. \|ΔRMS\| 82–3520 | макс. \|ΔRMS\| все | макс. \|cent\| все (эталон) | макс. \|cent\| 41–73 (эталон) | мед. Δresidual, dB | Итог |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| splice | 0 | 0 | 0.02 | 0.37 | 0.37 | 4.28 (2.54) | 4.28 (2.54) | -0.36 | FAIL |

## Непройденные точки (10)

| Кейс | Режим | Formant | Точка | Метрика | Эталон | Кандидат | Δ | Допуск |
|---|---|---:|---|---|---:|---:|---:|---|
| tr_-11 | splice | 0 | 41.2Hz | pitch_cents | 1.73 | -4.28 | 2.56 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-11 | splice | 0 | 55Hz | pitch_cents | -0.37 | -2.49 | 2.12 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-12 | splice | 0 | 55Hz | pitch_cents | -0.41 | -2.42 | 2.01 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-10 | splice | 0 | 41.2Hz | pitch_cents | 1.43 | -3.13 | 1.69 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-07 | splice | 0 | 41.2Hz | pitch_cents | 1.14 | -2.59 | 1.45 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-06 | splice | 0 | 41.2Hz | pitch_cents | 0.77 | -2.02 | 1.26 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-12 | splice | 0 | 41.2Hz | pitch_cents | 2.54 | -3.76 | 1.22 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-11 | splice | 0 | 61.74Hz | pitch_cents | -1.26 | -2.11 | 0.86 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-08 | splice | 0 | 41.2Hz | pitch_cents | 1.41 | -2.09 | 0.68 | |cand|≤max(2,|ref|) [20–20000 Hz] |
| tr_-09 | splice | 0 | 41.2Hz | pitch_cents | 1.88 | -2.29 | 0.41 | |cand|≤max(2,|ref|) [20–20000 Hz] |

Метрики и допуски: `../../tolerances.csv`. Полные строки: `results.csv`.
