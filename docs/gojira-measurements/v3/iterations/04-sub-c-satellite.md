# 04-sub-c · сателлит Chug как плагин (BuzzRigChug)

Дата 2026-12-21. База: `55e5e6b`. Пункт 2 бэклога 04-sub-c. Статус: **PARTIAL**: упаковка, редактор, пресеты и состояние проверены офлайн, хост и слух не проверены.

## Сделано

- `CMakeLists.txt`: цель `BuzzRigChug` (`juce_add_plugin`), форматы VST3, AU, Standalone. Коды: производитель `BzOt` (общий), плагин `BzCh` (BuzzRig `BzRg`, PolyShift `PShf`, конфликтов нет). AU: `aufx BzCh BzOt`. Bundle ID `com.BuzzOuter.BuzzRigChug`, имя `BuzzRig Chug`. `COPY_PLUGIN_AFTER_BUILD FALSE` до проверки в хосте. CLAP не подключён, в CMake оставлен комментарий с местом подключения (`clap_juce_extensions_plugin` на этой же цели).
- `src/satellite/ChugSatellitePlugin.cpp`: `createPluginFilter`.
- `src/satellite/ChugSatelliteEditor.h`: компактный редактор 560x320. Ручки Chug, Low Cut, Focus Freq, Out Trim, Sub Mix (рядом с Out Trim), переключатель Tight/Wide, Bypass, индикация PDC (отсчёты и мс, обновление 4 Гц), кнопки EXPORT/IMPORT (файл JSON). Цвета и шрифты только из `DesignTokens.h`. Виджеты и LookAndFeel BuzzRig не используются и не менялись, сателлит не тянет ресурсы BuzzRigAssets (новых встроенных ресурсов нет).
- `src/satellite/ChugSatelliteProcessor.h`: `exportPresetJson()` и `importPresetJson()` через `card::serializeCard/parseCard` (`{"schemaVersion":1,"module":"chug","params":{...},"assets":[]}`). Импорт сначала целиком валидирует карточку и проверяет наличие всех параметров хоста, и только потом применяет значения. Любая ошибка: ничего не применено. DSP, `processBlock` и ID параметров не менялись.
- `tests/buzzrig_chug_satellite_test.cpp` (цель `buzzrig_chug_satellite_test`, без зависимости от BuzzRig): 34 проверки.

## Проверено

Сборка Release arm64 в чистом worktree. `buzzrig_chug_satellite_test`: 34/34. Состав:
- PDC после конструктора 58 отсчётов (48 кГц), 115 на 96 кГц, не меняется при Bypass, после восстановления состояния без `prepareToPlay` равен исходному.
- Редактор создаётся.
- Экспорт, импорт и повторный экспорт дают побайтно тот же JSON. Out Trim -3,5 без шума float. Пример из контракта принят, недостающие параметры берут значения по умолчанию.
- Отклонены без частичного применения (значения и повторный экспорт не изменились): чужой module, строка вместо числа, число вместо bool, значение вне диапазона после корректного поля, неизвестный ключ enum, schemaVersion 2, NaN, Infinity, 1e999, не JSON, пустая строка, массив в корне, путь актива с `..`.
- Сохранение, открытие и повторное сохранение: 330 байт, байты равны. Мусорное состояние игнорируется.
- Выход конечен при Sub Mix 100 %.

`buzzrig_chug_shell_test` (в нём уже есть совпадение выхода BuzzRig и сателлита при `chugAdv_engine=1`, 8 случаев, блоки 64/512, Sub 0/50/100, Wide, bypass, Trim): 39/39 на DI A01, после подключения редактора к заголовку. Совпадение не дублировал.

Собраны `BuzzRigChug_VST3`, `_AU`, `_Standalone` в `build/` worktree (подпись ad-hoc, `moduleinfo.json` и `AudioComponents` с manufacturer `BzOt` на месте). Цели форматов BuzzRig и PolyShift не собирались, установленные плагины не тронуты.

## Не проверено

- `auval -v aufx BzCh BzOt` не прошёл: компонент не зарегистрирован в системе (`didn't find the component`), так как установка в `~/Library` запрещена условиями задачи. `pluginval` не найден. Валидация AU/VST3 и сканирование в REAPER остаются открытыми.
- Хост (REAPER): PDC в графе, восстановление проекта, автоматизация, два живых экземпляра.
- Слух и внешний вид редактора (скриншоты не снимались, соответствие `chug.jpeg` оценено только по составу элементов).
- Диалоги EXPORT/IMPORT (FileChooser) вручную не запускались, проверена только логика `exportPresetJson/importPresetJson`.
- CLAP, Windows/Linux.
- `buzzrig_smoke_test` и параметры BuzzRig не прогонялись (BuzzRig не менялся).

## Воспроизведение

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target buzzrig_chug_satellite_test buzzrig_chug_shell_test
./build/buzzrig_chug_satellite_test
./build/buzzrig_chug_shell_test docs/archive/v2/ab-verification/work/in/DI_A01.wav
cmake --build build --target BuzzRigChug_VST3 BuzzRigChug_AU BuzzRigChug_Standalone   # копирование выключено
```
