# 16-ui-gate · гейты, TIGHT и PRE-FX

**Итог.** На PRE-FX стоят три педали: Studio Gate, TIGHT (бывший CHUG) и Compressor. В шапке осталась одна ручка GATE, CHUG и окна ADV убраны. Звук, параметры и процессор не менялись. Предлагаемый статус: **partial** — хост, слух и вид смотрит владелец.

- **База:** `99fa134` (16-ui-boost; перенесено с `28acbb5`), ветка `v3-ui-b`, 24.12.2026, Release, Ninja, arm64.
- **Файлы:** новый `ui/tabs/PreFxTab.h`; `BuzzRigEditor.*`, `ui/IntegrationWidgets.h`, `ui/TipTexts.h`; удалён `ui/ChugAdvPanel.h`; тесты `integration_ui`, `gate_ui`, `trance_gate_connect`, `comp_connect`, `input_learn`.

## Что сделано

* Корпуса 340, 340 и 388 по макету `card-look-2`, режимы — рычажками (R68).
* Studio Gate: все настройки на педали; в окне `OPEN` / `CLOSED` и то, что он слушает.
* TIGHT: в `LEGACY` одна ручка AMOUNT, в `ADVANCED` свои ручки, BAND и футсвитч. SUB MIX виден, только если проект его использует.
* GATE в шапке: −96 подписано `OFF`, рядом `OPEN` / `CLOSED`. Пока работает Studio Gate, ручка приглушена и подписано `STUDIO GATE PLAYS` (`BYPASSED`).
* Кнопки −12 dB, LEARN, HQ, LIMIT и DOUBLER высотой 24; GATE, TRANSPOSE и DOUBLER стоят по координатам `16-ui-compact`.

## Параметр → орган

| Параметры | До | После |
|---|---|---|
| `kgOn`, `kgMode`, `kgDetector`, `gateAdv`: `kgThresh`, `kgRelease`, `kgHold`, `kgRange`, `kgHpf`, `kgBypass` | строка на PRE-FX и окно ADV | педаль Studio Gate |
| `chug` | ручка в шапке | AMOUNT на TIGHT (`LEGACY`) |
| `chugAdv_*` | окно ADV | педаль TIGHT (`ADVANCED`) |
| `comp*` | карточка | педаль Compressor |
| `tg*` | карточка на PRE-FX | та же карточка, открывается кнопкой `TRANCE GATE · SHOW` |
| `gateThresh` | ручка и переключатель | только ручка |

## Проверки

| Проверка | Итог |
|---|---|
| `integration_ui` (U01–U06, U14) | 331 из 331 |
| `gate_ui`, `pedal_ui`, `trance_steps_ui`, `trance_gate_connect`, `sections`, `chug_shell` | 12, 48, 44, 138, 53, 83: сбоев нет (`trance_gate_connect` после правки `E1`) |
| `limiter_connect`, `comp_connect`, `tremolo_connect`, `reverse_delay_connect`, `amp_cab_choice`, `ir_slots_ui`, `notices_ui`, `input_learn`, `synth`, `voice_edit` | 10 из 10 (`comp_connect` и `input_learn` после правки ожиданий) |
| `git diff --check` | чисто |
| Полный CTest | за ведущим |

**Изменённые ожидания:** эталон `U1` для `prefx`; `T4` (на PRE-FX 17 органов вместо 21); `GE3` без щелчка по переключателю GATE; `SV1`–`SV9` — ручки на педали, а не в окне; `PG5`, `TT*`, `GE1` — без двух окон ADV; `comp_connect` `E3` — рычажок вместо списка; `input_learn` `H` — `-12 dB`; `trance_gate_connect` `E1` — карточку сначала открывают.

## Отличия от макета и решения по месту

* **Trance Gate временно** открывается на PRE-FX кнопкой вместо педалей: четыре корпуса вместе не помещаются. Чат В переносит его на CREATIVE; при слиянии убрать `showTranceGate`, `tranceShown_`, `paintPreFxStage`, а `preFxTab_.onTrance` переключить на CREATIVE.
* Переключателя GATE в шапке нет; двойной щелчок по ручке возвращает −58.
* TIGHT `ADVANCED`: вместо «ADDS 58 SMP» показана общая задержка `PDC N SMP` — свою задержку Chug интерфейс не получает.
* Ручки одного движка скрыты, пока выбран другой.
* INPUT MODE, DOUBLER, стрелки пресетов и LIMIT выглядят по-прежнему, а не кнопками макета. Кнопка секции без «● ON», боковых гнёзд у корпусов нет. Вторая строка над педалями другая.
* Карточки личной доски, которые задевает правка: Chug (переключение и низ), Компрессор (атака), SUB (вес и гейты) — названия и места органов изменились.

## НЕ ПРОВЕРЕНО

* REAPER AU/VST3, Touch и Latch, VoiceOver, слух.
* Отрисовка до и после не мерялась.

Картинки: `Pitch-design/v3-ui/16-ui-gate/` — `prefx-mock-plugin.png`, `prefx-off-mock-plugin.png`, `prefx-trance.png`.
