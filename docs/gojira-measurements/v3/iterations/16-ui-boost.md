# 16-ui-boost · педаль BOOST

**Итог.** BOOST управляется только педалью на DRIVE: кнопки `BOOST`, `SET` и всплывающая панель из шапки убраны (R69). Звук, параметры и процессор не менялись. Предлагаемый статус: **partial** — хост и слух.

- **База:** `11f5e49` (16-ui-drive), ветка `v3-ui`, 24.12.2026, Release, Ninja, arm64.
- **Файлы:** `BuzzRigEditor.*`, `ui/tabs/DriveTab.h`, `ui/IntegrationWidgets.h` (панель удалена), `ui/TipTexts.h`, `tests/buzzrig_integration_ui_test.cpp`.

## Что сделано

* Шестая педаль: VOLUME, GAIN, ECHO, футсвитч, `ON · GLOBAL`. Секция DRIVE её не выключает.
* Две строки говорят, что получится: усиление AMP и Mix задержки, с пределами (`AMP IS OFF`, `AMP GAIN IS AT 10`, `OWN ECHO, DLY OFF`, `DLY MIX IS FULL`).
* MIDI Learn — правым кликом или режимом на футсвитче педали.
* `MISSING FILES` переехал на место BOOST в шапке и стал высотой 24.

## Параметр → орган

`boostOn`, `boostGain`, `boostLevel`, `boostDelay` — с шапки и панели на педаль.

## Проверки

| Проверка | Итог |
|---|---|
| `BO1`, `BO3`–`BO8`: одна педаль, один жест, горит при DRIVE OFF, суммы на краях, MIDI Learn (U04, U08, U09) | PASS |
| integration, pedal, notices, sections, relink, rig_ab, presets | 7 из 7; после правки цвета окна повторены integration и pedal |
| Полный CTest | за ведущим |

**Изменённые ожидания** (R69): проверки `BO1`–`BO8` переписаны под педаль; `BO2` (кнопки на всех вкладках) убрана вместе с кнопками; из списков панелей убран `SET`; эталон раскладки `drive`.

## Отличия от макета и остаток

* BOOST больше не виден с других вкладок: так решено R69.
* Значение VOLUME без знака `+`, ECHO с пробелом перед `%`: формат значений прежний.

## НЕ ПРОВЕРЕНО

* REAPER AU/VST3, педаль MIDI в живом окне, звук.

Картинки: `Pitch-design/v3-ui/16-ui-boost/drive-mock-plugin.png`.
