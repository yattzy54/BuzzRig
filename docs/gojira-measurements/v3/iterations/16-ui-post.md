# 16-ui-post · POST-FX и CREATIVE одним экраном

**Итог.** На обеих вкладках теперь ряд кнопок и один большой прибор с живым экраном (R76, R80, R90). Trance Gate переехал с PRE-FX на CREATIVE. Звук, параметры и процессор не менялись. Предлагаемый статус: **partial** — вид и хост смотрит владелец.

- **База:** `v3-ui` после `16-ui-pitch` (`fde3d4d`), ветка `v3-ui-c`, 24.12.2026, Release, Ninja, arm64.
- **Файлы:** новые `ui/tabs/StageTab.h`, `PostFxTab.h`, `CreativeTab.h`, `tests/buzzrig_post_ui_test.cpp`; `BuzzRigEditor.*`, `ui/CreativeCards.h`, `ui/TipTexts.h`, `CMakeLists.txt`, тесты `integration_ui`, `tremolo_connect`, `reverse_delay_connect`, `trance_gate_connect`.

## Что сделано

* **POST-FX:** Chord Hold → Tremolo → Delay → Reverse Delay → Reverb → Shimmer, по одному на экран. HOLD, TAP и FREEZE справа в ряду при любом открытом приборе.
* **CREATIVE:** Trance Gate (перед Amp) и Glitch → Bitcrusher → Radio → Grain Cloud.
* Название в ряду только показывает прибор. Лампа в кнопке включает эффект, не открывая его.
* Экраны: заливка — измеренный сигнал, линия — расчёт по ручкам. Без сигнала и в OFF остаётся расчёт.
* Выключенная секция: `SECTION OFF`, сохранённое положение и кнопка `TURN POST-FX ON` / `TURN PRE-FX ON`.
* Съём включён только у открытого прибора; скрытое или закрытое окно его выключает.
* Переключатели режимов по R68 вместо списков и сегментов.
* Открытый прибор помнится, пока окно открыто, в проект не пишется.

## Параметр → орган

| Параметры | До | После |
|---|---|---|
| `sfreeze_*`, `trem*`, `dly*`, `rdl*`, `rev*`, `shimmer*` | три страницы POST-FX | шесть приборов; `sfreeze_hold` и `shimmerFreeze` — в ряду |
| `tg*`, `tgStep01–32` | PRE-FX | CREATIVE, прибор TRANCE GATE |
| `glitch_*`, `radio_*`, `cloud_*`, `crush_*` | две страницы CREATIVE | четыре прибора |
| `glitch_bypass`, `radio_bypass` | кнопка BYPASS горит, когда выключено | `ON` / `OFF`, горит, когда звучит; параметр прежний |
| `mv_*` | карточка на CREATIVE | на PITCH, перенёс `16-ui-pitch` |

## Проверки

| Проверка | Итог |
|---|---|
| `buzzrig_post_ui_test`: PX1–PX10, PY1, PY2 — ряд ничего не пишет; у каждого параметра один орган, MIDI Learn и автоматизация; секции; HOLD / TAP / FREEZE; одиннадцать живых экранов на звуке; хвост после OFF | 22 из 22 |
| 15 наборов: smoke, integration_ui, post_ui, pedal_ui, gate_ui, ir_slots_ui, notices_ui, trance_steps_ui, amp_cab_choice, input_learn, comp / limiter / trance_gate / tremolo / reverse_delay connect | 15 из 15 на базе `fde3d4d` |
| U01 (100, 150, 200 %: в обходе integration_ui все приборы), U03, U06, U14 в этих наборах | PASS |
| Полный CTest | за ведущим |

**Изменённые ожидания:** порядок и место органов этих вкладок (`T1`, `T4`, `V1`, `V7`, `C1`, `D1`–`D10`, `P1`–`P6`, `ST1`, эталоны `U1` для `prefx`, `postfx`, `postfx2`). Проверки карточек Glitch, Radio, Cloud, Bitcrusher и Chord Hold (`D11`–`D15`, `GC`, `BC`, `V19`) заменены на `PX` / `PY` в новом тесте.

## Отличия от макета

* Trance Gate: волна — одна полоса над шагами, а не по каждому шагу; линия формы гейта считается по ручкам, `GATE %` не подписан.
* Glitch: нет стрелок от захвата к повторам и значков, действие шага написано словом; нет строки `SLICE … OF … STEP`.
* Легенды (IN, OUT, GAIN и т. п.) есть не на всех экранах. У Tremolo «сейчас» — правый край, бегущей черты нет; 2 мс фронты ядра не нарисованы.
* Reverb: нет первых отражений режима (ядро их наружу не отдаёт), справа уровень хвоста.
* Частоты написаны в Hz, не в kHz.

## Остаток и НЕ ПРОВЕРЕНО

* REAPER AU/VST3, слух, перетаскивание мышью в живом окне, VoiceOver.
* Нагрузка рисования экранов на потоке интерфейса не мерялась.
* Карточки Crusher, Cloud и Chord Hold окно больше не строит; описания оставлены, на них стоят stage-тесты.
* Предупреждение макета «FROZEN WITH NOTHING INSIDE» заменено на `WAITING FOR A NOTE` по признаку ядра (`14-shimmer-freeze`).
* Для слияния с `v3-ui-b`: убрать их временные `showTranceGate`, `tranceShown_`, `paintPreFxStage`; `preFxTab_.onTrance` должен открывать CREATIVE и `creativeTab().pick(0)`.

Картинки: `Pitch-design/v3-ui/16-ui-post/` — одиннадцать пар «макет / плагин». Сняты до переноса на `16-ui-pitch`: в ряду CREATIVE на них ещё видна временная кнопка MULTIVOICER.
