# «Чистый» после исправления Cab Type, 20.12.2026

Повторный замер полной цепочки с кабинетом Clean подтвердил вывод [первой проверки](pedal-rust-cab.md#7-чистый-какой-блок-даёт-расхождение). На тихом B02 разница составила +2.09 LU. Обе записи показали избыток в районе 1 кГц и недостаток верхов.

Во встроенном CLN изменены два существующих фильтра после ламповых каскадов в `NamAmpEngine.cpp`. Центр среза середины перемещён с 620 на 930 Гц, Q с 0.75 на 0.85, усиление с −2.5 на −5.5 dB. Верхняя полка теперь на 2600 Гц с +3 dB вместо 2400 Гц с +1.5 dB. В `NamAmpEngine.h` выходной уровень CLN снижен с −1.26 до −1.55 dB. Эти изменения действуют на все пресеты со встроенным CLN. NAM, кабинеты, другие усилители и эффекты сохранены.

| DI | Δ LU до → после | RMS разницы спектров, dB | Δ 1 кГц, dB | Пик после, dBFS |
|---|---:|---:|---:|---:|
| A03 | +0.31 → −0.06 | 5.94 → 4.94 | +8.9 → +5.2 | −12.84 |
| B02 | +2.09 → +0.43 | 5.83 → 4.38 | +7.7 → +5.4 | −18.47 |

Проверено по двум DI, использованным для настройки. Спектр после выравнивания громкости ещё отличается, в частности на 4 кГц на −10.9 / −7.1 dB. Субъективное звучание и другие DI не оценивались.

[До](../v2/pedal-lows/metrics-clean-baseline.csv) · [После](../v2/pedal-lows/metrics-clean-check.csv) · [AmpCab, 75 кейсов, 200 проверок без ошибок](../regression/runs/20261220-122745-clean-check-ampcab/summary.md).

Для повторения из корня проекта в окружении с numpy, scipy, soundfile и pyloudnorm

```sh
cmake --build build-pedal --target buzzrig_render
D=docs/gojira-measurements
W=$(mktemp -d)
python3 -I "$D/v2/pedal-lows/chain_eval.py" "$PWD/build-pedal/buzzrig_render" "$W" clean-repeat --only clean_stereo
BUZZRIG_RENDER="$PWD/build-pedal/buzzrig_render" python3 -I "$D/regression/regress.py" --block AmpCab --backend plugin --no-build --scratch "$W" --label clean-repeat-ampcab
```
