# Проверка BuzzRig 20.12.2026

[Основные измерения цепочек](../v2/pedal-lows/metrics-confirm-final.csv) сделаны на сборке с изменённым встроенным CLN. Изменение действует во всех пресетах с этим усилителем. На A03 и B02 получено −0.06 / +0.43 LU, на 4 кГц ещё −10.9 / −7.1 dB. [Подробности CLN](clean-check.md).

В chain_eval.py автоматизация педали из плана передаётся рендереру через `--automate-env`. Так промежуточные положения обрабатываются до DRT и RST. Раньше скрипт смешивал готовые выходы крайних положений. С новым методом A04 / B02 дают +0.25 / +0.35 LU. В AmpCab две новые проверки измеряют основную гармонику тихих нот RST по центральной половине секунды с окном Hann. Допуск ±3 dB выбран для обнаружения повторного подъёма на 13–16 dB.

## Дополнительные измерения Mix

REAPER 7.86, AU Archetype Gojira X, 48 кГц, первые 4 с S8, Apply track FX, отдельный проект. Уровни входа и выхода по 0 dB. Включены только Post FX и REV. Decay 50 %, Shimmer выключен, Low Cut 0 %, High Cut 100 %. Контрольные 75 и 100 % совпали с V2 в окнах анализа. [Четыре новых WAV](../regression/mix-reference) используются с тем же сопоставлением параметров, что и 75 %. В первом прогоне с ручным набором параметров пропущены фиксированные значения mapping.csv, из-за чего wet отклонялся на −2.55 dB. После перехода на единый mapping все точки прошли с исходным допуском ±0.5 dB.

| Mix | Dry эталона, dB | Dry BuzzRig, dB | Wet относительно 100 %, обе версии, dB |
|---|---:|---:|---:|
| 75 % | +0.06 | 0.00 | 0 |
| 80 % | −1.88 | −1.94 | 0 |
| 85 % | −4.38 | −4.44 | 0 |
| 90 % | −7.90 | −7.96 | 0 |
| 95 % | −13.92 | −13.98 | 0 |
| 100 % | ≤−100 | ≤−100 | 0 |

## Прогоны

В таблице учтены активные строки results.csv, включая агрегаты. Для Transpose, TransposeDI, WOW и OCT выставлен pitchHq=1, TransposeTrem проверен в Live. Первые прогоны выполнены до коррекции CLN. AmpCab, Reverb, цепочки, smoke и [автоматизация](automation-check.md) проверены после неё. Хеши и команды сохранены в run.json каждого прогона.

| Блок | Прошло | Ошибок |
|---|---:|---:|
| [TransposeDI](../regression/runs/20261220-122616-confirm-TransposeDI/summary.md) | 79 | 0 |
| [Transpose](../regression/runs/20261220-122658-confirm-Transpose/summary.md) | 504 | 0 |
| [WOW](../regression/runs/20261220-122712-confirm-WOW/summary.md) | 350 | 0 |
| [OCT](../regression/runs/20261220-122740-confirm-OCT/summary.md) | 129 | 0 |
| [WOWAuto](../regression/runs/20261220-122758-confirm-WOWAuto/summary.md) | 74 | 0 |
| [S4Drive](../regression/runs/20261220-122820-confirm-S4Drive/summary.md) | 37 | 0 |
| [TransposeTrem](../regression/runs/20261220-122822-confirm-TransposeTrem/summary.md) | 115 | 0 |
| [PHSR](../regression/runs/20261220-122834-confirm-PHSR/summary.md) | 69 | 0 |
| [DRT](../regression/runs/20261220-122843-confirm-DRT/summary.md) | 45 | 0 |
| [OD](../regression/runs/20261220-122858-confirm-OD/summary.md) | 45 | 0 |
| [EQ](../regression/runs/20261220-122911-confirm-EQ/summary.md) | 91 | 0 |
| [CHR](../regression/runs/20261220-122917-confirm-CHR/summary.md) | 117 | 0 |
| [Delay](../regression/runs/20261220-122945-confirm-Delay/summary.md) | 263 | 0 |
| [Gate](../regression/runs/20261220-122957-confirm-Gate/summary.md) | 46 | 0 |
| [Doubler](../regression/runs/20261220-123001-confirm-Doubler/summary.md) | 121 | 0 |
| [AmpCab](../regression/runs/20261220-123243-confirm-AmpCab/summary.md) | 203 | 0 |
| [Reverb](../regression/runs/20261220-123310-confirm-final-Reverb/summary.md) | 41 | 0 |

У HQ на tr_m12_A01 задержка +0.80 мс при допуске +2 мс. [Отдельный прогон](pitch-hq-wow-tremolo.md) показал 31 отклонение из 114 при применении критериев Live к HQ, в основном из-за остаточного звука после резкого стопа. АЧХ S4 и часть быстрых движений WOW имеют статус info. Нужна слуховая проверка, в особенности CLN и Rust.
