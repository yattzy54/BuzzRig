# 16-sat-pdc · уведомление о задержке в сателлитах

**ID и зависимости.** 16-sat-pdc, родитель 91cba53, зависимостей нет. Образец — `ChugSatelliteProcessor::setStateInformation` (04-sub-c-host).

**Симптом и гипотеза.** `setLatencySamples()` молчит, если число не изменилось. AU-хост подписывается после конструктора и после восстановления состояния может показать PDC 0. Гипотеза: Transpose (Live и HQ) и Multivoicer восстанавливают состояние без уведомления, когда задержка совпадает с текущей.

**Что меняем.**
- `src/satellite/TransposeSatelliteProcessor.h`, `setStateInformation`: после восстановления, если `getLatencySamples()` не изменился, вызывается `updateHostDisplay(withLatencyChanged(true))`. Если изменился, уведомление уже отправил `setLatencySamples()`, второе не добавляется.
- `src/satellite/MultivoicerSatelliteProcessor.h`, `setStateInformation`: то же, но задержка берётся из `core_->getLatencySamples()` (зависит только от частоты дискретизации, состоянием не меняется).
- Тесты: `tests/buzzrig_transpose_satellite_test.cpp` (раздел 8, `LatencyCounter`), `tests/buzzrig_multivoicer_test.cpp` (`testLatencyNotifications`, `LatencyCounter`).
- Не меняем: DSP, параметры, `processBlock`, `ChugSatelliteProcessor`, `third_party`.

**Воспроизведение.** Слушатель добавляется после конструктора, затем восстанавливается состояние. Сценарии: Live→Live, Live→HQ, HQ→Live, HQ→HQ, Multivoicer; повторное восстановление; тик таймера (`updateReportedLatency()`); `prepareToPlay` на 48 и 96 кГц; мусорная строка, пустое состояние и состояние чужого тега.

**Критерий успеха.** Ровно одно уведомление `latencyChanged` на каждое успешное восстановление. Ноль на мусорное, пустое и чужое состояние. Тик таймера и `prepareToPlay` без изменения задержки не добавляют уведомлений. Все прежние проверки проходят. Критерий записан до правки и не ослаблялся.

**Среда.** Исходная ревизия 91cba53, ветка `wave0-sat-pdc`, отдельное дерево. `third_party` подключён символическими ссылками на основное дерево, содержимое не менялось. Сборка: `cmake -S . -B b-pdc -G Ninja -DCMAKE_BUILD_TYPE=Release`, цели трёх тестов. JUCE и NAM взяты из основного дерева.

## Результаты

Проверки «до» — тесты на исходном коде с новыми проверками; «база» — исходные тесты на 91cba53.

| Тест | База (91cba53) | Новые проверки на старом коде | После правки |
|---|---|---|---|
| buzzrig_transpose_satellite_test | 76 PASS, 0 FAIL | 86 PASS, 9 FAIL (95 всего) | 95 PASS, 0 FAIL, rc 0 |
| buzzrig_multivoicer_test | 84/84 | 85/91, 6 FAIL | 91/91, rc 0 |
| buzzrig_chug_satellite_test | 42 PASS | не менялся | 42 PASS, rc 0 |

Причина падений одна: восстановление с неизменной задержкой (Live→Live, HQ→HQ, Multivoicer) не давало уведомления. Счётчик в части проверок накопительный, поэтому упали и следующие за таким восстановлением проверки таймера и `prepareToPlay`; сами эти пути уведомляли верно и до правки. Live→HQ и HQ→Live уже давали одно уведомление.

Прирост проверок: Transpose +19 (4 сценария × 3 проверки, 5 проверок на повторы/таймер/prepare, 2 на мусор), Multivoicer +7.

**Команды.**
```
cmake --build b-pdc --target buzzrig_transpose_satellite_test buzzrig_multivoicer_test buzzrig_chug_satellite_test
TMPDIR=<каталог> b-pdc/buzzrig_transpose_satellite_test
TMPDIR=<каталог> b-pdc/buzzrig_multivoicer_test
TMPDIR=<каталог> b-pdc/buzzrig_chug_satellite_test
```

## Проверки по общей приёмке (О1–О8)

| Пункт | Статус | Чем подтверждено |
|---|---|---|
| О1 побитность звука | НЕ ПРОВЕРЕНО | Рендер не делался. Правка не трогает DSP и `processBlock`, только уведомления в `setStateInformation`. |
| О2 нет выделений и блокировок в `processBlock` | PASS (косвенно) | Тест Transpose с подсчётом `operator new` проходит; `processBlock` не менялся. |
| О3–О4 частоты, блоки, переходы | НЕ ПРОВЕРЕНО | Не относится к правке; не запускалось. |
| О5 задержка равна измеренной | PASS (по значению) | Значения задержки в тестах не изменились: Live 58, HQ по тесту, Multivoicer 511 при 48 кГц. Измерения импульсом не делались. |
| О6 save → load → save | PASS | Существующие проверки состояния Transpose и Multivoicer, Chug 42/42. |
| О7 редактор | НЕ ПРОВЕРЕНО | Редактор не менялся; `buzzrig_integration_ui_test` не запускался. |
| О8 полный прогон | НЕ ПРОВЕРЕНО | Запущены только три теста по заданию. |

**Хост, слух.** НЕ ПРОВЕРЕНО. Проверка в AU/VST3 хосте (REAPER) и подтверждение в карточке `22-host-sats` не выполнялись. Звук не слушался.

## Сомнения

- `ChugSatelliteProcessor` всегда уведомляет при восстановлении. Это верно, пока задержка Chug не зависит от состояния. Образец не менялся.
- Двойное уведомление при восстановлении с изменившейся задержкой исключается сравнением значения до и после `setLatencySamples()`: если он уже уведомил, явный вызов не делается. Проверено сценариями Live→HQ и HQ→Live (ровно одно уведомление).
