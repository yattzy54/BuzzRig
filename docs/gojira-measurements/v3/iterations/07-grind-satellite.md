# 07-grind-satellite — BOOST // GRIND отдельным плагином

Статус: **PARTIAL**. Плагин `BuzzRigGrind` (VST3, AU, Standalone; BzOt/BzGr, `com.BuzzOuter.BuzzRigGrind`) собран, в хосте не проверен.

## Что сделано

- DSP — общий `src/buzzrig/dsp/GrindPedal.h`, тот же класс, что в BuzzRig.
- Карточка `grind` по таблице §4 (`src/card/modules/GrindDesc.h`): `grind` (72 %), `low_cut` (110 Гц), `mid_boost` (+4,5 дБ),
  `out_trim` (−1,5 дБ), `mode` (Grind / Tight Mid / Pre-EQ), `clip` (вкл.), `bypass`.
- `src/satellite/GrindSatellite{Processor,Editor,Plugin}`: состояние, JSON export/import с атомарной проверкой, `bypass` как
  bypass-параметр хоста, редактор на `DesignTokens.h` по `boost.jpeg`.
- `cmake/satellites/Grind.cmake`: плагин и тест. Корневой `CMakeLists.txt` не изменён: его должен подключить интегратор
  (`include` файлов `cmake/satellites/*.cmake` в конце).

## Изменение общего DSP

В `GrindPedal::Parameters` добавлены `lowCutHz` (по умолчанию 120) и `midBoostDb` (по умолчанию 6): без них параметры ТЗ
`low_cut` и `mid_boost` не имели бы действия. Решение исполнителя по их смыслу:

- Grind: частота HPF = `low_cut`, усиление колокола 1,5 кГц = `mid_boost`.
- Tight Mid: HPF = `low_cut`×250/120, колокол = `mid_boost`+2 дБ (прежние отличия от Grind сохранены).
- Pre-EQ: форма фиксирована, оба параметра и `clip` не действуют (в редакторе неактивны).
- Изменения на ходу сглаживаются (10 мс), коэффициенты обновляются раз в 32 семпла без сброса фильтров.

При значениях по умолчанию 120/6 выход побитно равен прежнему: временный дамп до и после правки (44,1/48/96 кГц, блоки
1/64/1024, переключения режимов, `clip` и bypass) совпал по `cmp`.

## Проверки (Ninja Release)

- `buzzrig_grind_satellite_test`: 57/57. Побитно с `GrindPedal` (44,1/48/96 кГц, блоки 1/64/512/1024, три режима, `clip`);
  побитно с BuzzRig (48/96 кГц, блоки 64/512, три режима, `low_cut` 120, `mid_boost` 6; остальные блоки выключены);
  параметры, JSON, состояние, bypass, редактор, 0 аллокаций в `processBlock`, независимость сглаживания от размера блока.
- `buzzrig_grind_test` 34/34, `buzzrig_grind_state_test` 20/20, `buzzrig_studio_drive_test` 34/34, `buzzrig_smoke_test` — успех.
- Снимок редактора из теста просмотрен.

В сравнении с BuzzRig сателлиту подаётся вход, задержанный на `getLatencySamples()` BuzzRig (58 семплов на 48 кГц,
115 на 96 кГц): в BuzzRig эта задержка стоит до Pre-FX.

## Не сделано и не проверено

- REAPER и другие хосты, `auval`, pluginval, запуск Standalone, прослушивание.
- Заявленная задержка 0, как у педали в BuzzRig; групповая задержка оверсэмплера при `clip` (около 4,5 семпла) не компенсируется.
- `mid_boost` в сателлите округляется до шага 0,1 дБ (сырое значение хоста для 6 дБ — 6,000001).
- В BuzzRig нет регуляторов Low Cut / Mid Boost и обмена пресетами `grind`; настройки сателлита 110/+4,5 звучат иначе, чем
  фиксированные 120/+6 в BuzzRig.
- Из макета не сделаны: список пресетов, индикаторы уровня, миниатюра АЧХ, выбор Hard/Soft; акцент — из `DesignTokens.h`, не янтарный.
- CPU не измерялся. CLAP не подключён.
