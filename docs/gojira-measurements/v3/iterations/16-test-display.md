# 16-test-display · Диагностика падений оконных тестов без дисплея

База: `1ee7b84` (`main`). Сборка: `build-orch-m3` (Ninja, Release).

## Что сделано

1. В `src/buzzrig/BuzzRigEditor.cpp` (`showAmpCabOffer()`) добавлена проверка
   `juce::Desktop::getInstance().getDisplays().displays.isEmpty()`: при отсутствии
   экрана диалог `AlertWindow` не создаётся (чтобы исключить обращение к `0x4` в
   `getParentMonitorArea`), а `ampCabOfferPending_` остаётся ожидающим до появления окна с экраном.
2. В `cmake/Tests.cmake` добавлен `SKIP_RETURN_CODE 77` для всех регистрируемых CTest-тестов.
3. Во всех четырёх тестах добавлена диагностика количества дисплеев `INFO  displays=<N>`:
   - `tests/buzzrig_routing_test.cpp`: при `displays=0` часть F (`AlertWindow`, F1–F4) явно
     пропускается (`SKIP  F1-F4 ...`), а тест завершается кодом `77` (CTest `Skipped`, без ложного `PASS` и без `SIGSEGV`),
     остальные проверки A–E выполняются полностью.
   - `tests/buzzrig_integration_ui_test.cpp`: при `displays=0` пропуск `showMenuAsync` для снимков
     `presets-menu-*` с явным `SKIP`.
   - `tests/buzzrig_pedal_ui_test.cpp`, `tests/buzzrig_amp_cab_choice_test.cpp`: печать `INFO  displays=<N>`.

## Диагностика окружения и разделение причин

- В текущей macOS-сессии (внутри стандартной песочницы):
  - `Connection Invalid error for service com.apple.hiservices-xpcservice` присутствует в stderr,
  - тем не менее JUCE видит **`displays=1`**, и все диалоги/меню работают без `SIGSEGV`.
- Вывод: отказ `hiservices-xpcservice` в песочнице **сам по себе не равен** `displays=0` и не вызывает
  падения по `0x4`. Подтверждённая мера защиты — явная проверка `displays.isEmpty()` перед
  открытием `AlertWindow` и `PopupMenu::showMenuAsync`.

## Проверки (`build-orch-m3`, изолированные каталоги)

- `buzzrig_routing_test`: **PASS** (2.63 с, `displays=1`, части A–F выполнены).
- `buzzrig_amp_cab_choice_test`: **PASS** (5.66 с, `displays=1`).
- `buzzrig_pedal_ui_test`: **PASS** (14.32 с).
- `buzzrig_integration_ui_test` (до правки, в той же сессии): **272 PASS, 2 FAIL, 0 SIGSEGV** (146.49 с).
  Оба `FAIL` — `T10` и `T10b` (ожидаемый хеш/порядок старых параметров до `24-legacy-remove`, к дисплею отношения не имеют; будут обновлены перед финальным прогоном).

## Остаток

- Запуск в действительно безэкранной сессии (`displays=0`, например без WindowServer) не воспроизводился в этой машине с активным дисплеем (`displays=1`). Статус: `partial`.
