# BuzzRig v3 · Доска задач

Единственное место, где хранятся **статусы**. Описания задач — в [TASKS.md](TASKS.md), цифры и выводы — в `iterations/<ID>.md`, общее ТЗ — в [IMPLEMENTATION.md](IMPLEMENTATION.md).

[Релизы и волны](TASKS.md#план-работ) · [Задания оркестраторам](ORCHESTRATORS.md) · Фильтр из этой папки — `python3 board.py release MVP`.

**Статусы:** `✅ DONE` · `🟡 PARTIAL` · `🔄 IN_PROGRESS` · `➡️ NEXT` · `⬜ TODO` · `⛔ BLOCKED`

**Мониторинг** (из корня репозитория): `python3 docs/gojira-measurements/v3/board.py` — сводка, `show <ID>` — карточка, `set <ID> <статус>` — смена статуса, `check` — сверка с TASKS.md. Обзор ниже и счётчики этапов пересчитывает скрипт.

**Правило для агентов:** одна подзадача — одна короткая строка. Метрики и историю пиши в `iterations/<ID>.md`, а не в доску. Ядро без собственного слуха остаётся ✅, если его прослушивание ведёт другая строка.

---

<!-- overview:begin (board.py sync, не править вручную) -->

**Всего 338** · ✅ 81 · 🟡 213 · 🔄 1 · ➡️ 0 · ⬜ 43 · ⛔ 0

## Сейчас в работе (1)

| ID | Волна | Задача |
|---|---|---|
| 🔄 [`11-nam-resample`](TASKS.md) | 1.0 R3 | NAM на 44,1 и 96 кГц без потери верха |

## Можно брать по порядку волн (31)

| ID | Волна | Задача |
|---|---|---|
| 🟡 [`22-host-prep`](TASKS.md) | MVP M6 | сборка, проекты и чек-лист для хоста |
| 🟡 [`16-test-display`](TASKS.md) | MVP M6 | Диагностика падений оконных тестов без дисплея |
| 🟡 [`16-ui-nav`](TASKS.md) | 1.0 U3 | Навигация, фокус и области нажатия |
| 🟡 [`16-ui-settings`](TASKS.md) | 1.0 U3 | Settings и масштаб окна |
| 🟡 [`16-ui-brand`](TASKS.md) | 1.0 U3 | Убрать лишний BuzzOuter |
| 🟡 [`16-ui-pitch`](TASKS.md) | 1.0 U4 | SUB + AIR и гармонии |
| 🟡 [`16-ui-nam`](TASKS.md) | 1.0 U4 | Вкладка NAM для NAM-педалей |
| 🟡 [`16-ui-drive`](TASKS.md) | 1.0 U4 | DRIVE |
| 🟡 [`16-ui-gate`](TASKS.md) | 1.0 U4 | Гейты, Chug и PRE-FX |
| 🟡 [`16-ui-boost`](TASKS.md) | 1.0 U4 | Педаль BOOST |
| 🟡 [`16-ui-mod-eq`](TASKS.md) | 1.0 U4 | MOD и EQ с кнопкой PRE-EQ |
| 🟡 [`16-ui-post`](TASKS.md) | 1.0 U4 | POST-FX и CREATIVE |
| 🟡 [`16-ui-amp-cab`](TASKS.md) | 1.0 U4 | AMP, CAB, IR и восстановление файлов |
| 🟡 [`16-ui-synth-controls`](TASKS.md) | 1.0 U4 | SYNTH и специальные контролы |
| 🟡 [`16-ui-verify`](TASKS.md) | 1.0 U5 | Регрессия дизайн-системы |
| 🟡 [`04-chug-meter`](TASKS.md) | 1.0 R4a | Индикация ослабления активного движка TIGHT |
| 🟡 [`04-chug-labels`](TASKS.md) | 1.0 R4a | Быстрые palm mute в проверочной выборке |
| 🟡 [`09-switch`](TASKS.md) | 1.0 R4b | Исключить потерю и повтор атак при Live ↔ HQ |
| ⬜ [`09-reset`](TASKS.md) | 1.0 R4b | Проверить reset и host bypass Transpose |
| ⬜ [`09-switch-cpu`](TASKS.md) | 1.0 R4b | Уложить смену качества в бюджет 96 кГц / 64 |
| 🟡 [`09-hq-phase`](TASKS.md) | 1.0 R4b | Удержать строй 82+103 на 44,1 кГц |
| ⬜ [`09-hq-stereo`](TASKS.md) | 1.0 R4b | Проверить фазу в момент смены доминирующего канала |
| 🟡 [`09-poly-rt`](TASKS.md) | 1.0 R4b | Согласовать Tracking Mode и PDC PolyShift без message loop |
| 🟡 [`09-ab-click`](TASKS.md) | 1.0 R4b | Вернуть чувствительность C2 к щелчкам A/B |
| ⬜ [`21-dual-chain`](TASKS.md) | 1.5 E1 | две ветви Amp/Cab |
| ⬜ [`11-nam-amp`](TASKS.md) | 1.5 E1 | отдельный NAM-усилитель и локальная библиотека моделей |
| ⬜ [`21-amp-dynamics`](TASKS.md) | 1.5 E1 | Реакция усилителя на игру |
| ⬜ [`25-swell`](TASKS.md) | 1.5 E2 | Auto Swell |
| ⬜ [`16-ui-chain`](TASKS.md) | 1.5 U6 | Обзор фактической цепи |
| ⬜ [`16-ui-history`](TASKS.md) | 1.5 U6 | История Undo и Redo |
| ⬜ [`16-ui-live`](TASKS.md) | 1.5 U6 | Live View для игры |

## Резерв по запросу (9)

| ID | Волна | Задача |
|---|---|---|
| 🟡 [`09-hq-track`](TASKS.md) | Резерв X5 | Сохранить фазу при сближении и разделении пиков |
| 🟡 [`09-hq-low`](TASKS.md) | Резерв X5 | Отличить низкую пару от модуляции одной ноты в опыте X5 |
| 🟡 [`09-live-splice`](TASKS.md) | Резерв X5 | Снизить побочные линии Live на неточных интервалах |
| 🟡 [`04-chug-focus`](TASKS.md) | Резерв X4 | Low Cut и Focus для низких строев |
| 🟡 [`04-chug-recovery`](TASKS.md) | Резерв X4 | Независимое время возврата низа |
| 🟡 [`04-chug-adaptive`](TASKS.md) | Резерв X4 | Возврат низа по интервалам между ударами |
| 🟡 [`04-chug-detector`](TASKS.md) | Резерв X4 | Чувствительность атаки и избыток низа |
| ⬜ [`11-cab-room`](TASKS.md) | Резерв X3 | Ранние отражения и открытый корпус |
| ⬜ [`11-piezo`](TASKS.md) | Резерв X2 | Piezo отдельным путём |

## Нужен человек (14)

| ID | Волна | Задача | Ждёт |
|---|---|---|---|
| ⬜ [`16-ui-look`](TASKS.md) | MVP M1 | просмотр каркаса | можно сейчас |
| ⬜ [`22-host-sats`](TASKS.md) | MVP M6 | сателлиты и вкладки BuzzRig в живом REAPER | можно сейчас |
| ⬜ [`22-listen`](TASKS.md) | MVP M6 | прослушивание накопленных изменений BuzzRig | можно сейчас |
| 🟡 [`00b-v4`](TASKS.md) | MVP M1 | настоящий проект v4 | можно сейчас |
| ⬜ [`16-output`](TASKS.md) | MVP M6 | OUTPUT на BUZZ | можно сейчас |
| ⬜ [`22-loopback`](TASKS.md) | MVP M6 | аппаратная задержка | можно сейчас |
| ⬜ [`22-ab`](TASKS.md) | 1.0 R5 | слепое сравнение с Gojira | 22-host-sats, 22-listen, 22-tone-benchmark |
| ⬜ [`22-host-final`](TASKS.md) | 1.0 R5 | повторная проверка в хосте и на слух | 24-mvp!, 22-vst3-sdk, 24-bank, 18-tracker!, 22-host-sats, 22-listen |
| ⬜ [`11-cab-drive-ab`](TASKS.md) | 1.5 E1 | Сверка DYNAMICS с реальным динамиком | можно сейчас |
| ⬜ [`11-cab-real-ab`](TASKS.md) | 1.0 R3 | Расчётные и физически снятые IR | можно сейчас |
| ⬜ [`11-cab-capture`](TASKS.md) | 1.5 E1 | Собственные или заказные снятые IR | 11-cab-real-ab! |
| ⬜ [`24-mvp`](TASKS.md) | MVP M6 | Приёмка кандидата MVP владельцем | 22-host-prep!, 22-host-sats!, 22-listen!, 16-ui-look!, 16-output!, 00b-v4!, 22-loopback! |
| 🟡 [`16-ui-decision`](TASKS.md) | 1.0 U2 | Выбор компоновки владельцем | можно сейчас |
| ⬜ [`16-ui-accept`](TASKS.md) | 1.0 U5 | Приёмка нового интерфейса в хосте | можно сейчас |

## Ждут зависимости или решения (20)

| ID | Волна | Задача | Ждёт |
|---|---|---|---|
| ⬜ [`07-nam-capture`](TASKS.md) | 1.5 E1 | режим «NAM capture» для Fuzz, OD, DRT и Grind | 11-nam-amp |
| ⬜ [`09-hq-onset`](TASKS.md) | Резерв X5 | Разделить короткую атаку и устойчивые гармоники HQ | 09-hq-retouch! |
| 🟡 [`04-chug-chain`](TASKS.md) | 1.0 R4a | Вес и атака после компрессора, Drive и AMP | 04-chug-labels! |
| ⬜ [`00d-tc09-shape`](TASKS.md) | Резерв X2 | Chug Advanced: сила среза по атаке и удержание низких нот | после решения R18 |
| ⬜ [`22-vst3-sdk`](TASKS.md) | 1.0 R5 | JUCE с VST3 SDK 3.8 или новее | 24-bank |
| ⬜ [`22-release`](TASKS.md) | 1.0 R5 | финальный прогон | 24-rights!, 24-notices!, 24-names!, 22-host-final!, 22-ab! |
| ⬜ [`11-cab-impedance`](TASKS.md) | Резерв X3 | Взаимодействие оконечника и нагрузки CAB | 21-amp-dynamics |
| ⬜ [`11-amp-memory`](TASKS.md) | 1.0 R3 | Сброс огибающей перегруза при переходе через CLEAN | 11-nam-resample |
| ⬜ [`11-lead-alias`](TASKS.md) | 1.0 R3 | LEAD на Gain 10 без ухудшения алиасинга S9 | 11-amp-memory |
| ⬜ [`11-clean-range`](TASKS.md) | 1.0 R3 | Отклик CLEAN на сильный вход и педали | 11-lead-alias |
| ⬜ [`11-amp-apart`](TASKS.md) | 1.0 R3 | Различимость четырёх усилителей после слияния | 11-clean-range |
| ⬜ [`24-amp-levels`](TASKS.md) | 1.0 R4 | Стереогромкость программ и запас CLEAN с BOOST | 11-amp-apart |
| ⬜ [`24-boost-tails`](TASKS.md) | 1.0 R4 | Раннее снятие BOOST на затухании | 11-lead-alias |
| ⬜ [`22-tone-benchmark`](TASKS.md) | 1.0 R5 | Десять сценариев готового звука | 24-bank, 22-host-final |
| ⬜ [`12-palm-eq-connect`](TASKS.md) | Резерв X2 | Подключение Palm EQ | 12-palm-eq-detect! |
| ⬜ [`24-bank`](TASKS.md) | 1.0 R4 | Заводская библиотека 1.0 | 24-amp-levels |
| ⬜ [`25-split`](TASKS.md) | 1.5 E1 | Low/High Split для Dual Amp | 21-dual-chain |
| ⬜ [`16-ui-actions`](TASKS.md) | 1.5 U6 | Действия отдельной педали | 16-ui-history |
| ⬜ [`16-ui-locks`](TASKS.md) | 1.5 U6 | Блокировка настроек при выборе пресета | 16-ui-history, 24-bank |
| ⬜ [`16-ui-preview`](TASKS.md) | 1.5 U6 | Прослушивание пресетов с возвратом | 16-ui-history, 24-bank |

<!-- overview:end -->

---

## Дерево этапов и подзадач (00–22)

### P0 · сохранность сессий и первый комплект

<details open>
<summary><b>00 · База, фикстуры и замеры M0–M2</b> — 15/20 готово, 4 частично</summary>

- ✅ `00a` — исходная сборка, 130 параметров, S1 побайтно ([отчёт](iterations/00a.md))
- `00b` · фикстуры Legacy
  - ✅ `00b-od-drt` — v4 → v7 → reload ([отчёт](iterations/00b-od-drt.md))
  - ✅ `00b-chug` — Legacy Chug 0/50/100%, 13 сценариев ([отчёт](iterations/00b-chug.md))
  - 🟡 `00b-v4` — встроенные Amp/Cab ✅; осталось: реальный проект v4 с внешними ресурсами и хост ([отчёт](iterations/00b-v4.md))
  - ✅ `00b-v4-nam-ir` — производная v4 с NAM + custom Cab A ([отчёт](iterations/00b-v4-nam-ir.md))
  - ✅ `00b-nam-cab` — NAM + `cabSecOn=0` при закрытом/открытом окне ([отчёт](iterations/00b-nam-cab.md))
  - ✅ `00b-restore-override` — гонка override при restore исправлена ([отчёт](iterations/00b-restore-override.md))
- `00c` · базовые дефекты M0
  - ✅ `00c-pdc` — база воспроизведена (исправлено в `01a`/`01b`) ([отчёт](iterations/00c-pdc.md))
  - ✅ `00c-delay` — база воспроизведена (исправлено в `02a`) ([отчёт](iterations/00c-delay.md))
- 🟡 `00d` · Chug TC-09 / M1
  - ✅ `00d-tc09-a` — база на `6e2f246` ([отчёт](iterations/00d-tc09-a.md))
  - ✅ `00d-tc09-b` — повторяемость эталона Thall ([отчёт](iterations/00d-tc09-b.md))
  - 🟡 `00d-tc09-full` — F0 и восстановление измерены, цели на низких нотах не выполнены, M1 24/84; осталось: слух ([отчёт](iterations/00d-tc09-full.md))
  - 🟡 `00d-chug-research` — принцип разобран, три своих схемы не лучше Legacy и Advanced; осталось: слух ([отчёт](iterations/00d-chug-research.md))
  - ⬜ `00d-tc09-shape` — Chug Advanced: сила среза по атаке и удержание низких нот
- `00e` · инвентаризация M2
  - ✅ `00e` — Rabea X / Colossus Fuzz ([отчёт](iterations/00e.md))
  - ✅ `00e-vintage` — 5 точек, 28 рендеров ([отчёт](iterations/00e-vintage.md))
  - ✅ `00e-modern` — 5 точек, 28 рендеров ([отчёт](iterations/00e-modern.md))
  - ✅ `00e-boost` — Fortin Grind, линейный фильтр ([отчёт](iterations/00e-boost.md))
  - ✅ `00e-nam` — инвентаризация `NamAmpEngine` ([отчёт](iterations/00e-nam.md))
</details>

<details>
<summary><b>01 · PDC и ресемплер NAM</b> — 6/6 готово</summary>

- ✅ `01a` — сухой WOW в PDC ([отчёт](iterations/01a.md))
- ✅ `01b` — OCT в PDC ([отчёт](iterations/01b.md))
- ✅ `01c` — голоса OCT −12/−24 ([отчёт](iterations/01c.md))
- ✅ `01c-ref` — сравнение лага OCT с Gojira X ([отчёт](iterations/01c-ref.md))
- ✅ `01c-nam` — задержка и непрерывность ресемплера NAM ([отчёт](iterations/01c-nam.md))
- ✅ `01-host` — AU/VST3 без UI в REAPER, 28/28 ([отчёт](iterations/01-host.md))
</details>

<details>
<summary><b>02 · Сброс и обход Post-FX</b> — 2/2 готово</summary>

- ✅ `02a` — возврат старого Delay/Reverb при жёстком обходе ([отчёт](iterations/02a.md))
- ✅ `02b` — сброс при restore/SR, рампа обхода Delay ([отчёт](iterations/02b.md))
</details>

<details>
<summary><b>03 · Каркас модулей, миграции и restore</b> — 5/5 готово</summary>

- ✅ `03a` — JSON-адаптер карточки модуля ([отчёт](iterations/03a.md))
- ✅ `03b` — регистрация параметров из `ModuleDesc` ([отчёт](iterations/03b.md))
- ✅ `03b-build` — восстановлена сборка `BuzzRig` ([отчёт](iterations/03b-build.md))
- ✅ `03c` — реестр миграций v1→v7 ([отчёт](iterations/03c.md))
- ✅ `03-restore` — TC-08 через сохранение/открытие в REAPER ([отчёт](iterations/03-restore.md))
</details>

<details open>
<summary><b>04 · Chug (Legacy / Advanced + Sub Mix)</b> — 11/28 готово, 17 частично</summary>

- ✅ `04-chug-audit` — Аудит детектора, фильтров и проверки быстрых риффов ([отчёт](iterations/04-chug-audit.md))
- 🟡 `04-chug-labels` — Быстрые palm mute в проверочной выборке ([отчёт](iterations/04-chug-labels.md))
- 🟡 `04-chug-chain` — Вес и атака после компрессора, Drive и AMP ([отчёт](iterations/04-chug-chain.md))
- ✅ `04-chug-idle` — Стоимость октавного голоса при Sub Mix 0 % ([отчёт](iterations/04-chug-idle.md))
- 🟡 `04-chug-meter` — Индикация ослабления активного движка TIGHT ([отчёт](iterations/04-chug-meter.md))
- 🟡 `04-chug-sub-out` — Убрать октавный голос и добавочную задержку CHUG ([отчёт](iterations/04-chug-sub-out.md))
- ✅ `04-chug-cleanup` — Убрать остатки встроенного саба
- ✅ `04-chug-coverage` — Вернуть проверки CHUG после удаления Sub Mix
- 🟡 `04-chug-reset` — Первая атака после сброса и Tuner Mute
- 🟡 `04-chug-fade` — Провал уровня при смене LEGACY ↔ ADVANCED
- 🟡 `04-chug-focus` — Low Cut и Focus для низких строев ([отчёт](iterations/04-chug-focus.md))
- 🟡 `04-chug-recovery` — Независимое время возврата низа ([отчёт](iterations/04-chug-recovery.md))
- 🟡 `04-chug-adaptive` — Возврат низа по интервалам между ударами ([отчёт](iterations/04-chug-adaptive.md))
- 🟡 `04-chug-detector` — Чувствительность атаки и избыток низа ([отчёт](iterations/04-chug-detector.md))
- `04-tc09` · диагностика детектора Thall (без правок DSP)
  - ✅ `04-tc09-c` — ошибка +6…+12 dB только на нотах −30 dBFS ([отчёт](iterations/04-tc09-c.md))
  - ✅ `04-tc09-d` — сравнение признака HP 226/840 ([отчёт](iterations/04-tc09-d.md))
  - ✅ `04-tc09-e` — уровень + нарастание над минимумом ([отчёт](iterations/04-tc09-e.md))
  - ✅ `04-tc09-f` — проверка фиксированной задержки Thall ≈11 мс ([отчёт](iterations/04-tc09-f.md))
  - ✅ `04-tc09-g` — изолированные синтетические щипки ([отчёт](iterations/04-tc09-g.md))
- ✅ `04-core` — общее ядро Legacy/Advanced, Legacy побитно; M1 ведётся в `00d-tc09-full`, слух в `04-sub-c` ([отчёт](iterations/04-core.md))
- 🟡 `04-sub-a` — голос −12 st с ФНЧ 125 Гц; осталось слепое сравнение срезов ([отчёт](iterations/04-sub-a.md))
- ✅ `04-sub-b` — сумма, 53/58/115 отсчётов, bypass, автоматизация 0→100→0 ([отчёт](iterations/04-sub-b.md))
- 🟡 `04-sub-c` — `chugAdv_*`, сателлит и оверлей на одном DSP; осталось: слух, realtime, G3, `04-chug-switch`, `04-chug-96k` ([хост](iterations/04-sub-c-host.md), [хвосты](iterations/04-sub-c-tails.md), [G3](iterations/04-sub-c-g3.md), [UI](iterations/04-sub-c-ui.md), [сателлит](iterations/04-sub-c-satellite.md), [ручные проверки](iterations/04-sub-c-manual.md)) ([отчёт](iterations/04-sub-c.md))
- 🟡 `04-sat-fix` — три дефекта сателлита Chug исправлены офлайн; осталось: повтор в REAPER ([отчёт](iterations/04-sub-c-satellite-fix.md))
- 🟡 `04-sub-limit` — Sub Mix не выше 50 %; осталось: хост, слух ([отчёт](iterations/04-sub-limit.md))
- 🟡 `04-sub-remove` — убрать ручку Sub Mix из Chug; осталось: хост, мышь; Import пресета в сателлите ([отчёт](iterations/04-sub-remove.md))
- 🟡 `04-chug-switch` — смена за 10 мс, проверены шаг и точные нули. Провал уровня разбирает `04-chug-fade`, остались хост и слух ([отчёт](iterations/04-chug-switch.md))
- 🟡 `04-chug-96k` — 96/511 без превышений, остались 96/64, REAPER и слух ([отчёт](iterations/04-chug-96k.md))
</details>

<details open>
<summary><b>05 · Pedal NAM</b> — 3/21 готово, 18 частично</summary>

- ✅ `05-nam-reset` — сброс NAM-ядра и ресемплеров ([отчёт](iterations/05-nam-reset.md))
- ✅ `05-nam-validate` — отклонение повреждённых моделей до публикации ([отчёт](iterations/05-nam-validate.md))
- 🟡 `05-pedal-nam` — слот Pedal NAM, 204/204; осталось: слух, реальные модели, хост ([отчёт](iterations/05-pedal-nam.md))
- 🟡 `05-routing-ux` — типы `pedal`/`amp`/`amp+cab`/`IR` и диалог Cab, 104/104; осталось: сеть TONE3000, живое окно, хост ([отчёт](iterations/05-routing-ux.md))
- 🟡 `05-pedal-ui` — полоса Pedal NAM и меню LOAD FILE, 34/34; осталось: живое окно, хост ([отчёт](iterations/05-pedal-ui.md))
- 🟡 `05-amp-cab-choice` — кнопка `CAB: ASK/OFF/KEEP`, 22/22; осталось: живое окно ([отчёт](iterations/05-amp-cab-choice.md))
- 🟡 `05-nam-start` — модель NAM готова с первого отсчёта; осталось: хост, слух ([отчёт](iterations/05-nam-start.md))
- 🟡 `05-amp-start` — первые 15 мс усилителя; осталось: хост, слух ([отчёт](iterations/05-amp-start.md))
- 🟡 `05-amp-click` — щелчка при старте, сбросе и смене канала нет, на тишине ниже −290 dBFS; осталось: хост, слух ([отчёт](iterations/05-amp-click.md))
- 🟡 `05-nam-switch-click` — переход встроенный → NAM на тишине не выше −108 dBFS (было −28); осталось: хост, слух ([отчёт](iterations/05-nam-switch-click.md))
- 🟡 `05-nam-stale` — после паузы от 0,5 с возврат NAM не выше −107 dBFS (было −10,7); осталось: хост, слух ([отчёт](iterations/05-nam-stale.md))
- 🟡 `05-nam-start-click` — старт с NAM на тишине не выше −107 dBFS (было −39…−57); осталось: хост, слух ([отчёт](iterations/05-nam-start-click.md))
- 🟡 `05-pedal-dc` — уровень тишины модели вычитается, на тишине не выше −94 dBFS (было −51); осталось: хост, слух ([отчёт](iterations/05-pedal-dc.md))
- 🟡 `05-pedal-swap` — смена и удаление Pedal NAM под звуком без щелчка: 15 мс уход, 30 мс неслышный разгон, 15 мс ввод; осталось: хост, слух ([отчёт](iterations/05-pedal-swap.md))
- 🟡 `05-amp-stale` — усилитель после паузы начинает из тишины, возврат на тишине не выше −112 dBFS (было −3…−16); осталось: хост, слух ([отчёт](iterations/05-amp-stale.md))
- 🟡 `05-nam-bad-file` — неполный или повреждённый .nam даёт ошибку, а не чтение чужой памяти; осталось: хост, WaveNet с нехваткой весов ([отчёт](iterations/05-nam-bad-file.md))
- ✅ `05-nam-retire` — модели NAM не теряются при опоздавшей уборке: новая ждёт места, старая играет ([отчёт](iterations/05-nam-retire.md))
- 🟡 `05-amp-swap` — смена и удаление NAM в играющем AMP без щелчка и паузы: 30 мс неслышный разгон, 15 мс переход; осталось: хост, слух ([отчёт](iterations/05-amp-swap.md))
- 🟡 `05-amp-cab-global` — значение Amp+Cab для новых проектов; осталось: живое меню и новый проект в REAPER ([отчёт](iterations/05-amp-cab-global.md))
- 🟡 `05-nam-pedal-chain` — четыре NAM-педали подряд в движке и процессоре, порядок сохраняется (R71); осталось: вкладка, хост, слух ([отчёт](iterations/05-nam-pedal-chain.md))
- 🟡 `05-pedal-block` — Pedal NAM при блоке больше подготовленного; осталось: хост, слух ([отчёт](iterations/05-pedal-block.md))

</details>

<details open>
<summary><b>06 · Fuzz (Vintage / Modern)</b> — 1/7 готово, 6 частично</summary>

- 🟡 `06-vintage` — 59/65 критериев против Rabea X; осталось: 40–63 Гц в ограничении, слух, хост ([отчёт](iterations/06-vintage.md))
- 🟡 `06-modern` — режим Modern, база для подгонок; осталось: слух, хост ([отчёт](iterations/06-modern.md))
- 🟡 `06-modern-fit2` — 60/65 критериев, Vintage побитно прежний; осталось: слух, хост ([отчёт](iterations/06-modern-fit2.md))
- 🟡 `06-modern-fit3` — переход на малом уровне точнее, 60/65; осталось — `06-modern-fit4`, слух, хост ([отчёт](iterations/06-modern-fit3.md))
- 🟡 `06-modern-fit4` — 62 из 65, V8 и V5.a проходят, звук заменён везде (R25); осталось: V7.c 2,22, Treble 0 1,53, слух, хост ([отчёт](iterations/06-modern-fit4.md))
- 🟡 `06-fuzz-controls` — динамика Vintage и ход ручек тембра ([аудит](iterations/06-fuzz-controls.md))
- ✅ `06-fuzz-peak` — Удерживать OVER после повторной перегрузки
</details>

<details open>
<summary><b>07 · Boost / Grind / OD / DRT</b> — 1/13 готово, 11 частично</summary>

- ✅ `07-s4` — сверка АЧХ S4 OD/DRT с Gojira X ([отчёт](iterations/07-s4.md))
- 🟡 `07-drt-filter` — закон ручки Filter DRT; осталось: слух, хост ([отчёт](iterations/07-drt-filter.md))
- 🟡 `07-drt-lf` — НЧ-закон DRT; осталось: слух, хост ([отчёт](iterations/07-drt-lf.md))
- 🟡 `07-od-tone` — закон ручки Tone OD; осталось: слух, хост ([отчёт](iterations/07-od-tone.md))
- 🟡 `07-od-stale` — педали DRIVE и MOD и Cab после выключения не доигрывают старый звук; осталось: хост, слух ([отчёт](iterations/07-od-stale.md))
- 🟡 `24-mute-stale` — после тюнера и смены раскладки DRIVE тишина (было до −2,6 dBFS), хвосты эффектов тоже гаснут; осталось: хост, слух ([отчёт](iterations/24-mute-stale.md))
- 🟡 `07-od-drive-lf` — НЧ-закон OD при малом Drive; осталось: слух, хост ([отчёт](iterations/07-od-drive-lf.md))
- 🟡 `07-od-small-signal` — мягкое насыщение OD; осталось: H2 на 1 кГц, 2 точки на 44,1/96 кГц, слух, хост ([отчёт](iterations/07-od-small-signal.md))
- 🟡 `07-grind` — HPF + пик ~1,5 кГц + переключаемая сатурация + Pre-EQ
- 🟡 `07-studio-drive` — выбор OD/DRT/Grind/Fuzz с кроссфейдом 15 мс, 34/34; осталось: слух, хост ([отчёт](iterations/07-studio-drive.md))
- 🟡 `07-drive-chain` — Пять педалей DRIVE одной цепочкой, любые вместе (R99); осталось: слух, хост ([отчёт](iterations/07-drive-chain.md))
- 🟡 `07-sat` — плагин `BuzzRig Grind`: 57/57; хост и слух не проверены ([отчёт](iterations/07-grind-satellite.md))
- ⬜ `07-nam-capture` — режим «NAM capture» для Fuzz, OD, DRT и Grind
</details>

### P1 · гитарный тракт

<details>
<summary><b>08 · Gate / Key-Input</b> — 2/6 готово, 4 частично</summary>

- ✅ `08-core` — независимый детектор и gain, синтетическая M3 ([отчёт](iterations/08-core.md))
- 🟡 `08-key-host` — Studio Gate и External Key, AU/VST3 в REAPER 10/10; осталось: слух ([отчёт](iterations/08-key-host.md))
- ✅ `08-zuul-ref` — эталон Zuul: мягкий экспандер ≈2:1 без гистерезиса ([отчёт](iterations/08-zuul-ref.md))
- 🟡 `08-gate-expander` — режим Expander, хост совпадает с рендерером; осталось: слух ([отчёт](iterations/08-gate-expander.md))
- 🟡 `08-gate-ui` — Gate/Expander, кнопка и индикатор Key в редакторе, 12/12; осталось: живое окно ([отчёт](iterations/08-gate-ui.md))
- 🟡 `08-sat` — плагин `BuzzRig Gate` с шиной Key: 167/167; хост и слух не проверены ([отчёт](iterations/08-gate-satellite.md))
</details>

<details open>
<summary><b>09 · Transpose (PolyShift / BuzzRig)</b> — 7/26 готово, 15 частично</summary>

- `09-hq-stop` · хвост после жёсткого стопа
  - 🟡 `09-hq-stop` — покадровый гейт опоры; осталось: 82,4 Гц −12 st (−25,9 при цели −30 дБ), слух, хост ([отчёт](iterations/09-hq-stop.md))
  - ✅ `09-hq-stop-ref` — сравнение с Gojira X ([отчёт](iterations/09-hq-stop-ref.md))
  - 🟡 `09-hq-stop-di` — ограничитель хвоста, Ultra +7 FAIL ([отчёт](iterations/09-hq-stop-di.md))
  - 🟡 `09-hq-stop-ultra` — опережение защиты атаки 15 мс, +7 st PASS при 48 кГц; остаются tier A и 44,1 кГц ([отчёт](iterations/09-hq-stop-ultra.md))
- ✅ `09-hq-attack` — тихие атаки HQ: систематического опоздания нет, 213 атак разобраны ([отчёт](iterations/09-hq-attack.md))
- 🟡 `09-hq-retouch` — HQ размазывает касание струны после затухания; пары для слуха готовы, DSP не менялся; осталось: слух, затем решение о правке ([отчёт](iterations/09-hq-retouch.md))
- 🟡 `09-hq-cpu` — кадр HQ ускорен побитно; остались REAPER и R19 ([отчёт](iterations/09-hq-cpu.md))
- 🟡 `09-live` — Live ±2 разобран, тест эха A02 прошёл; остались хост и 13 слепых пар ([отчёт](iterations/09-live.md))
- 🟡 `09-sat` — плагин `BuzzRig Transpose`: 76/76, паритет с BuzzRig 200/200; без `tonality`, хост и слух не проверены ([отчёт](iterations/09-transpose-satellite.md))
- ✅ `09-audit` — Аудит точности и переходов Transpose ([отчёт](iterations/09-audit.md))
- ✅ `09-review` — Ревью Transpose на 639c95b ([отчёт](iterations/09-review.md))
- ✅ `09-pdc` — Согласовать PDC BuzzRig и сателлита с аудиотрактом
- ⬜ `09-reset` — Проверить reset и host bypass Transpose
- 🟡 `09-ab-click` — Вернуть чувствительность C2 к щелчкам A/B
- ✅ `09-low-out` — Вывести эксперимент двух частот из поставочного Ultra
- ⬜ `09-switch-cpu` — Уложить смену качества в бюджет 96 кГц / 64
- ⬜ `09-hq-stereo` — Проверить фазу в момент смены доминирующего канала
- 🟡 `09-switch` — Исключить потерю и повтор атак при Live ↔ HQ
- 🟡 `09-poly-rt` — Согласовать Tracking Mode и PDC PolyShift без message loop
- ✅ `09-m4-grid` — Измерять строй и побочные линии на парах частот
- 🟡 `09-hq-phase` — Удержать строй 82+103 на 44,1 кГц
- 🟡 `09-hq-track` — Сохранить фазу при сближении и разделении пиков
- 🟡 `09-live-splice` — Снизить побочные линии Live на неточных интервалах
- 🟡 `09-hq-low` — Отличить низкую пару от модуляции одной ноты в опыте X5
- ⬜ `09-hq-onset` — Разделить короткую атаку и устойчивые гармоники HQ
- 🟡 `09-hq-envelope` — Проверить сохранение тембра гитары в HQ
</details>

<details>
<summary><b>10 · Pre-FX</b> — 0/8 готово, 8 частично</summary>

- 🟡 `10-eq` — ядро Pre-EQ 38/38; осталось: параметры и подключение в процессор, хост ([отчёт](iterations/10-eq.md))
- 🟡 `10-comp` — ядро VCA/Opt 77/77, статика на 100 Гц 0,364 dB > 0,3, эталона нет; осталось: подключение, хост ([отчёт](iterations/10-comp.md))
- 🟡 `10-wow` — дефект: клики/провалы при быстром Pedal на блоках ≥512; осталось: `10-wow-fix`, живая запись ([отчёт](iterations/10-wow.md))
- 🟡 `10-wow-fix` — клики и провалы при движении педали убраны; осталось: возврат на 0 % — `10-wow-heel`, хост, слух ([отчёт](iterations/10-wow-fix.md))
- 🟡 `10-wow-heel` — на ровных нотах провал не глубже −0,7 дБ (было −7,5); на аккордах и живых DI почти без изменений; осталось: хост, слух ([отчёт](iterations/10-wow-heel.md))
- 🟡 `10-comp-connect` — подключён на PRE-FX, старый звук побитно; осталось: хост и слух ([отчёт](iterations/10-comp-connect.md))
- 🟡 `10-eq-connect` — Pre-EQ подключён на MOD между Chorus и Amp, по умолчанию выключен; осталось: хост, слух, CPU ([отчёт](iterations/10-eq-connect.md))
- 🟡 `10-eq-bypass` — Pre-EQ зависит только от своей кнопки, старые проекты прежние (R55); осталось: слух, хост ([отчёт](iterations/10-eq-bypass.md))
</details>

<details>
<summary><b>11 · Amp / Cab</b> — 5/49 готово, 32 частично</summary>

- ✅ `11-cln` — избыток 1 кГц даёт Cab Clean, верх — Cab и Amp вместе; слух пройден, R22: новый кабинет в `11-cln-cab` ([отчёт](iterations/11-cln.md))
- 🟡 `11-amp-double` — шум фильтров Amp, Reverb, Delay, OD и DRT ниже −120 дБ на заводских ручках; осталось: хост, слух HOT и BUZZ на большом Gain ([отчёт](iterations/11-amp-double.md))
- 🟡 `11-cln-cab` — новый кабинет Clean в новых проектах и программах 15–17, старые побитно прежние; осталось: слух, хост ([отчёт](iterations/11-cln-cab.md))
- 🟡 `11-cab-96k` — встроенные кабинеты и свои IR в новых проектах выше 48 кГц как на 48 (на 96 кГц до 0,25 LU), старые побитно; осталось: хост, слух ([отчёт](iterations/11-cab-96k.md))
- 🟡 `11-amp-voices` — R103, повторная проверка различимости и приёмка в REAPER ([отчёт](iterations/11-amp-voices.md))
- 🟡 `11-lead-slo` — LEAD по Soldano SLO-100
- 🟡 `11-rhythm-rectifier` — RHYTHM по MESA DUAL RECTIFIER 2025
- 🟡 `11-clean-twin` — CLEAN по 1973 Fender Twin Reverb
- ✅ `11-amp-review` — Офлайн-ревью встроенных усилителей 9b6711e..c80d482 ([отчёт](iterations/11-amp-review.md))
- ⬜ `11-amp-memory` — Сброс огибающей перегруза при переходе через CLEAN
- ⬜ `11-lead-alias` — LEAD на Gain 10 без ухудшения алиасинга S9
- ⬜ `11-clean-range` — Отклик CLEAN на сильный вход и педали
- ⬜ `11-amp-apart` — Различимость четырёх усилителей после слияния
- 🟡 `11-buzz-mzero` — BUZZ под MZero Overdrive в новых проектах, старые побитно; осталось: слух, хост, три допуска FAIL ([отчёт](iterations/11-buzz-mzero.md))
- 🟡 `11-rust` — середина: вне допуска одна треть на B01; верх выше 6 кГц теряет RST; осталось: слух, нужен ли открытый верх ([отчёт](iterations/11-rust.md))
- ⬜ `11-piezo` — Piezo отдельным путём
- 🟡 `11-cab-align` — кнопка ALIGN на CAB: предложить, применить, отменить; шаг задержки 0,01 мс; осталось: хост, слух ([отчёт](iterations/11-cab-align.md))
- 🟡 `11-cab-dynamics` — DYNAMICS после суммы IR, при 0 % побитно; осталось: хост, слух ([отчёт](iterations/11-cab-dynamics.md))
- 🟡 `11-cab-mics` — шесть микрофонов в списках CAB A и B, лицензия указана (R95); осталось: слух, хост ([отчёт](iterations/11-cab-mics.md))
- ✅ `11-cab-audit` — Аудит физики CAB и DYNAMICS ([отчёт](iterations/11-cab-audit.md))
- 🟡 `11-cab-phase` — Фаза встроенных пар CAB в моно
- 🟡 `11-cab-load` — Нагрузка DYNAMICS до микширования
- 🟡 `11-cab-cal` — Шкала DYNAMICS для AMP и NAM
- 🟡 `11-cab-excursion` — Ход диффузора и профиль корпуса
- 🟡 `11-cab-distance` — Эффект близости каждого микрофона
- ⬜ `11-cab-drive-ab` — Сверка DYNAMICS с реальным динамиком
- 🟡 `11-cab-motor` — Нелинейность мотора и подвеса
- 🟡 `11-cab-positions` — Позиции микрофонов на диффузоре
- ⬜ `11-cab-room` — Ранние отражения и открытый корпус
- 🟡 `11-cab-heat` — Тепловая компрессия катушки
- ⬜ `11-cab-impedance` — Взаимодействие оконечника и нагрузки CAB
- 🟡 `11-cab-capsule` — Угол и перегрузка микрофона
- ⬜ `11-cab-capture` — Собственные или заказные снятые IR
- 🟡 `11-nam-calibration` — на 48 кГц модель звучит как в ядре NAM; на 44,1 и 96 кГц теряется верх, см. `11-nam-resample`; осталось: хост, слух, фильтр 14 Гц ([отчёт](iterations/11-nam-calibration.md))
- 🔄 `11-nam-resample` — NAM на 44,1 и 96 кГц без потери верха
- ⬜ `11-cab-real-ab` — Расчётные и физически снятые IR
- 🟡 `11-cab-blends` — три пары и одна замена измерены, настройки для банка готовы; осталось: выбор владельца, хост ([отчёт](iterations/11-cab-blends.md))
- 🟡 `11-ir-start` — IR кабинета готов с первого отсчёта; осталось: хост, слух начала рендера ([отчёт](iterations/11-ir-start.md))
- 🟡 `11-conv-race` — гонка при загрузке IR во время игры; осталось: хост, слух ([отчёт](iterations/11-conv-race.md))
- 🟡 `11-cab-double` — шум фильтров −138 дБ и ниже, встроенные IR побитно прежние; осталось: хост, слух ([отчёт](iterations/11-cab-double.md))
- ✅ `11-mir-cpu` — шесть слотов до 500 мс проходят, узкое место — цепочка с HQ ([отчёт](iterations/11-mir-cpu.md))
- 🟡 `11-mir-dsp` — шесть IR-слотов в BuzzRig: параметры, сохранение, A/B, пропавшие файлы, Mute и Solo; старые проекты побитно; осталось: CPU на свободной машине, хост, слух ([отчёт](iterations/11-mir-dsp.md))
- 🟡 `11-mir-ui` — органы A–F на CAB, перетаскивание файлов, причина молчания слота; 94/94; осталось: живое окно, хост, слух ([отчёт](iterations/11-mir-ui.md))
- 🟡 `11-ir-sphere` — шар IR BALL на третьей странице CAB, по умолчанию выключен, старые проекты побитно; FAIL: при разной громкости IR вращение меняет уровень до 3,1 дБ; вид принят; осталось: хост, слух ([отчёт](iterations/11-ir-sphere.md))
- 🟡 `11-mir-level` — кнопка MATCH LEVELS на карточке ALIGN: слоты IR равны по громкости на сыгранном; осталось: хост, слух ([отчёт](iterations/11-mir-level.md))
- 🟡 `11-mir-align6` — ALIGN на все играющие слоты с опорным на выбор, один APPLY и UNDO; осталось: хост, слух на своих IR ([отчёт](iterations/11-mir-align6.md))
- ✅ `11-nam-library` — библиотека моделей .nam: поиск, фильтры, избранное, кэш; окно и подключение в `11-nam-amp` ([отчёт](iterations/11-nam-library.md))
- ⬜ `11-nam-amp` — отдельный NAM-усилитель и локальная библиотека моделей
- 🟡 `11-slot-click` — Скачок при смене IR под нагрузкой ([отчёт](iterations/11-slot-click.md))
</details>

<details>
<summary><b>12 · EQ и Palm EQ</b> — 0/5 готово, 4 частично</summary>

- 🟡 `12-palm-eq` — ядро и тест 44/44; критерий не выполнен — `12-palm-eq-detect` ([отчёт](iterations/12-palm-eq.md))
- 🟡 `12-doubler` — `doublerLayout` Legacy/Studio, 18/19; осталось: D6 в `16-test-debt`, слух, хост ([отчёт](iterations/12-doubler.md))
- 🟡 `12-eq-position` — EQ перед Cab или в конце тракта, по умолчанию как раньше; осталось: хост, слух ([отчёт](iterations/12-eq-position.md))
- 🟡 `12-palm-eq-detect` — спад и ручная чувствительность классы не разделяют, критерий FAIL; в «Резерве» по R32 ([отчёт](iterations/12-palm-eq-detect.md))
- ⬜ `12-palm-eq-connect` — Подключение Palm EQ

</details>

<details>
<summary><b>13 · Пространство (Delay / Reverb / Duck)</b> — 0/4 готово, 4 частично</summary>

- 🟡 `13-duck` — Delay wet-only 0…18 dB, 5/200 мс, Legacy побитно; открыты слух и хост ([отчёт](iterations/13-duck.md))
- 🟡 `13-fdn` — Room/Hall/Plate + WetDucker, M6 и Legacy PASS; слух, коммерческие режимы и хост открыты ([отчёт](iterations/13-fdn.md))
- 🟡 `13-glide` — точность Time 12/12, AU/VST3 в REAPER; осталось: слух переходов, Gojira X, CPU ([отчёт](iterations/13-glide.md))
- 🟡 `13-fx-tails` — Хвост дозвучивает после выключения эффекта (R91) ([отчёт](iterations/13-fx-tails.md))
</details>

<details>
<summary><b>14 · Shimmer & Freeze</b> — 0/4 готово, 4 частично</summary>

- 🟡 `14-shimmer` — отдельный FDN, Legacy побитно; осталось: слух, хост ([отчёт](iterations/14-shimmer.md))
- 🟡 `14-freeze` — 60 с: дрейф ≤0,63 дБ, 28/28 postfx; осталось: слух, хост с бесконечным хвостом ([отчёт](iterations/14-freeze.md))
- 🟡 `14-sat` — плагин `BuzzRig Shimmer` с кнопкой Freeze: 75/75; хост и слух не проверены ([отчёт](iterations/14-shimmer-satellite.md))
- 🟡 `14-shimmer-freeze` — Shimmer молчит при заранее нажатом FREEZE ([отчёт](iterations/14-shimmer-freeze.md))
</details>

<details>
<summary><b>15 · Radio / Lo-Fi</b> — 1/3 готово, 2 частично</summary>

- ✅ `15-core` — ядро Radio, A1–A9 PASS; слух и хост ведутся в `15-sat` ([отчёт](iterations/15-core.md))
- 🟡 `15-sat` — плагин `BuzzRig Radio`: 64/64; хост и слух не проверены ([отчёт](iterations/15-radio-satellite.md))
- 🟡 `15-radio-int` — Radio на CREATIVE, побитно равен сателлиту, по умолчанию выключен; осталось: хост, слух ([отчёт](iterations/15-radio-int.md))
</details>

<details>
<summary><b>16 · Интеграция и UI</b> — 17/62 готово, 36 частично</summary>

- 🟡 `16-tabs` — 8 вкладок, пресеты, MIDI Learn, 77/77; осталось: живое окно, хост ([отчёт](iterations/16-tabs.md))
- ⬜ `16-output` — проверка OUTPUT на узкой полосе BUZZ в AU/VST3 при 100/150/200%
- 🟡 `16-sat-pdc` — уведомление о задержке в сателлитах; осталось: хост: PDC после открытия проекта ([отчёт](iterations/16-sat-pdc.md))
- 🟡 `16-tabs-order` — новый порядок вкладок по R12, 117/117, старый звук побитно; осталось: живое окно и хост ([отчёт](iterations/16-tabs-order.md))
- 🟡 `16-ui-shell` — карточка EffectCard, страницы PageSwitch, карта вкладок; осталось: живое окно ([отчёт](iterations/16-ui-shell.md))
- 🟡 `16-ui-creative` — полные карточки Glitch, Radio, Multivoicer, не подключены; осталось: живое окно ([отчёт](iterations/16-ui-creative.md))
- 🟡 `16-ui-synth` — полная карточка Guitar Synth, не подключена; осталось: живое окно ([отчёт](iterations/16-ui-synth.md))
- 🟡 `16-ui-tract` — 12 карточек на PITCH, DRIVE, MOD, AMP, EQ, CAB, вторые страницы; осталось: живое окно ([отчёт](iterations/16-ui-tract.md))
- 🟡 `16-tooltips` — подсказки видны в BuzzRig и PolyShift, тексты переписаны, недостающие добавлены в `16-tooltips-fill`; осталось: REAPER ([отчёт](iterations/16-tooltips.md))
- 🟡 `16-tooltips-fill` — подсказки у всех подключённых органов, 240 текстов сверены с кодом; осталось: REAPER ([отчёт](iterations/16-tooltips-fill.md))
- 🟡 `16-panel-fixes` — открыта не больше чем одна панель, Escape её закрывает, DOUBLER доступен там, где слышен; звук прежний; осталось: хост ([отчёт](iterations/16-panel-fixes.md))
- 🟡 `16-amp-glass` — Glass Core на AMP и голова на CAB, встроенные шрифты во всех плагинах, звук и состояние побитно прежние; вид и яркость ламп приняты владельцем; осталось: хост ([отчёт](iterations/16-amp-glass.md))
- 🟡 `16-gestures` — все органы окна пишут автоматизацию жестами, 311 параметров, 0 нарушений; осталось: Touch и Latch в REAPER ([отчёт](iterations/16-gestures.md))
- ✅ `16-ui-spec` — дизайн-система, стандарты и план внедрения ([отчёт](iterations/16-ui-spec.md))
- 🟡 `16-ui-rig-safe` — копия на занятую сторону A/B спрашивает; осталось: хост ([отчёт](iterations/16-ui-rig-safe.md))
- 🟡 `16-ui-preset-mark` — имя пресета и звёздочка изменений; осталось: хост ([отчёт](iterations/16-ui-preset-mark.md))
- ✅ `16-ui-prototype` — Макеты PITCH, DRIVE и оболочки, U01–U03 на макете проходят, живым гитаристом не проверено ([отчёт](iterations/16-ui-prototype.md))
- 🟡 `16-ui-decision` — Выбор компоновки владельцем
- ✅ `16-ui-compact` — все вкладки одним экраном в прежнем каркасе, размеры для кода; живым гитаристом не проверено ([отчёт](iterations/16-ui-compact.md))
- ✅ `16-ui-eq-look` — макеты: прежние эквалайзеры, кнопка PRE-EQ в ряду моделей, новый блок пресетов и RIG A/B, без SIMPLE и TONE3000; ответа владельца ещё нет ([отчёт](iterations/16-ui-eq-look.md))
- ✅ `16-ui-switches` — макеты трёх видов переключателя, владелец выбрал рычажок; в JUCE не проверено ([отчёт](iterations/16-ui-switches.md))
- ✅ `16-ui-nam-slots` — макет: четыре NAM-педали в прежней отделке, принят владельцем без полоски с рисунком ([отчёт](iterations/16-ui-nam-slots.md))
- ✅ `16-ui-card-look` — прежняя отделка педалей и SYNTH, макеты приняты (R87) ([отчёт](iterations/16-ui-card-look.md))
- ✅ `16-ui-mod-voicer` — MOD принят (R86), Multivoicer переделывает `16-ui-voicer-look` (R84) ([отчёт](iterations/16-ui-mod-voicer.md))
- ✅ `16-ui-voicer-look` — Multivoicer с четырьмя голосами вокруг общего экрана, макет принят (R92) ([отчёт](iterations/16-ui-voicer-look.md))
- ✅ `16-ui-postfx-look` — POST-FX с большим прибором и экранами, макет принят (R90) ([отчёт](iterations/16-ui-postfx-look.md))
- ✅ `16-ui-creative-look` — макет CREATIVE как EQ, с Trance Gate; владелец взял вариант 1 и живые экраны; в JUCE не проверено ([отчёт](iterations/16-ui-creative-look.md))
- 🟡 `16-creative-live` — Данные для живых экранов CREATIVE (R80) ([отчёт](iterations/16-creative-live.md))
- 🟡 `16-post-live` — Данные для живых экранов POST-FX (R90)
- ✅ `16-ui-ir-loader` — макеты CAB и IR, владелец взял вариант с шаром; в JUCE не проверено ([отчёт](iterations/16-ui-ir-loader.md))
- ✅ `16-ui-cab-art` — кабинеты и микрофоны рендером, макет принят (R83) ([отчёт](iterations/16-ui-cab-art.md))
- ✅ `16-ui-amp-types` — семь типов усилителей в одном ряду, макет принят (R87) ([отчёт](iterations/16-ui-amp-types.md))
- 🟡 `16-ui-tokens` — Цвет, типографика и геометрия ([отчёт](iterations/16-ui-tokens.md))
- 🟡 `16-ui-pedal` — общий корпус педали и переключатель режимов, OCT собран на нём; осталось: хост ([отчёт](iterations/16-ui-pedal.md))
- 🟡 `16-ui-states` — при выключенной секции педали пишут SECTION OFF, лампы гаснут; осталось: хост ([отчёт](iterations/16-ui-states.md))
- 🟡 `16-ui-nav` — 12 вкладок по R45/R51/R67, новый блок пресетов и RIG A/B, точки секций отдельно, `Esc` возвращает фокус; осталось: хост, часть зон шапки (`16-ui-gate`) ([отчёт](iterations/16-ui-nav.md))
- 🟡 `16-ui-settings` — меню `UI` с `Fit`, 100/110/125/150/175/200 %; осталось: меню и `Fit` в REAPER ([отчёт](iterations/16-ui-settings.md))
- 🟡 `16-ui-brand` — в окне остался только `BUZZRIG`; осталось: вид у владельца ([отчёт](iterations/16-ui-brand.md))
- 🟡 `16-ui-pitch` — PITCH: BEND, OCT, SUB + AIR и 4-голосный Multivoicer с общим экраном; осталось: живая игра, MIDI, хост ([отчёт](iterations/16-ui-pitch.md))
- 🟡 `16-ui-nam` — вкладка NAM с четырьмя NAM-педалями по порядку тракта (R51); осталось: хост, слух, порог предупреждения о перегрузке ([отчёт](iterations/16-ui-nam.md))
- 🟡 `16-ui-drive` — DRIVE: GRIT, OD, DIRT, FUZZ и SAW на одном экране по порядку тракта; осталось: хост, слух ([отчёт](iterations/16-ui-drive.md))
- 🟡 `16-ui-gate` — PRE-FX: Studio Gate, TIGHT и Compressor; в шапке одна ручка GATE; осталось: хост, слух, вид ([отчёт](iterations/16-ui-gate.md))
- 🟡 `16-ui-boost` — BOOST только педалью на DRIVE, кнопки и панель из шапки убраны (R69); осталось: хост, слух ([отчёт](iterations/16-ui-boost.md))
- 🟡 `16-ui-mod-eq` — MOD тремя педалями с живыми экранами, Pre-EQ кнопкой на EQ; осталось: хост, слух, вид ([отчёт](iterations/16-ui-mod-eq.md))
- 🟡 `16-ui-post` — POST-FX и CREATIVE одним экраном с живыми приборами, Trance Gate на CREATIVE; осталось: вид, хост ([отчёт](iterations/16-ui-post.md))
- 🟡 `16-ui-amp-cab` — AMP, CAB и IR разведены по макетам с шаром, слотами A–F и выравниванием; осталось: хост, вид ([отчёт](iterations/16-ui-amp-cab.md))
- 🟡 `16-ui-synth-controls` — SYNTH одним прибором с четырьмя окнами и затуханием перед WAITING; осталось: хост, гитара/MIDI вживую, вид ([отчёт](iterations/16-ui-synth-controls.md))
- ⬜ `16-ui-chain` — Обзор фактической цепи
- 🟡 `16-ui-verify` — регрессия звука, памяти, состояния и параметров пройдена, поправлен дефект ячеек PLANNED; осталось: нагрузка живых экранов, хост, слух, живое окно ([отчёт](iterations/16-ui-verify.md))
- ⬜ `16-ui-accept` — Приёмка нового интерфейса в хосте
- ⬜ `16-ui-history` — История Undo и Redo
- ⬜ `16-ui-actions` — Действия отдельной педали
- ⬜ `16-ui-locks` — Блокировка настроек при выборе пресета
- ⬜ `16-ui-preview` — Прослушивание пресетов с возвратом
- ⬜ `16-ui-live` — Live View для игры
- ⬜ `16-ui-look` — просмотр каркаса владельцем
- ✅ `16-test-debt` — три известных падения тестов ([отчёт](iterations/16-test-debt.md))
- 🟡 `16-test-display` — Диагностика падений оконных тестов без дисплея
- 🟡 `16-test-runner` — единый прогон тестов и CI; осталось: зелёный CI на GitHub, сборка на Linux ([отчёт](iterations/16-test-runner.md))
- ✅ `16-sanitizers` — ASan, UBSan и TSan на всех тестах и стрессе: ошибка битого .nam исправлена, гонка задержки обезврежена ([отчёт](iterations/16-sanitizers.md))
- 🟡 `16-race-fix` — задержка у хоста исправляется сама, последнее положение MIDI-педали не теряется; осталось: хост ([отчёт](iterations/16-race-fix.md))
- ✅ `16-test-tails` — остатки тестовой оснастки ([отчёт](iterations/16-test-tails.md))
</details>

### P2 · творческие функции, расширения и поставка

<details>
<summary><b>17 · Glitch / Stutter</b> — 0/3 готово, 3 частично</summary>

- 🟡 `17-stutter` — Stutter/Texture: сателлит `BuzzRig Glitch`, 79/79; в BuzzRig не подключён, хост и слух открыты ([отчёт](iterations/17-sat.md))
- 🟡 `17-laser` — Laser по временной огибающей шага, pitch(t) ≤13 центов; слух открыт ([отчёт](iterations/17-sat.md))
- 🟡 `17-glitch-int` — Glitch на CREATIVE между Shimmer и Radio, побитно как сателлит, шаги на сетке с учётом задержки, щелчок при смене режима убран; осталось: хост, слух ([отчёт](iterations/17-glitch-int.md))
</details>

<details>
<summary><b>18 · Анализ нот</b> — 0/3 готово, 3 частично</summary>

- 🟡 `18-tracker` — `NoteTracker`: синтетика M8 PASS; на DI p95 начала 228 мс, нет ручной разметки ([отчёт](iterations/18-tracker.md))
- 🟡 `18-tracker-latency` — ноты определяются раньше, есть E1 и F1; цель p95 ≤ 60 мс не достигнута; осталось: разметка, слух, хост ([отчёт](iterations/18-tracker-latency.md))
- 🟡 `18-di-labels` — 159 нот на 8 отрывках, черновик принят владельцем разом; осталось: проверить по одной ноты отложенного отрывка
</details>

<details>
<summary><b>19 · Guitar Synth / Overlord</b> — 0/4 готово, 4 частично</summary>

- 🟡 `19-mono` — Mono в сателлите `BuzzRig Synth`, 920/920; реальный DI и хост открыты ([отчёт](iterations/19-sat.md))
- 🟡 `19-arp` — Arp по 1/8 от MIDI-нот; хост открыт ([отчёт](iterations/19-sat.md))
- 🟡 `19-poly` — аудио Poly ≥99,4 % на синтетике, октавные двузвучия не распознаются; реальный DI открыт ([отчёт](iterations/19-sat.md))
- 🟡 `19-synth-int` — Guitar Synth на вкладке SYNTH, подмес между Chug и компрессором, паритет с сателлитом, по умолчанию выключен; осталось: хост, слух, CPU ([отчёт](iterations/19-synth-int.md))
</details>

<details>
<summary><b>20 · Multivoicer / Harmonizer</b> — 0/5 готово, 5 частично</summary>

- 🟡 `20-voices` — сателлит `BuzzRig Multivoicer`, M8 ≤0,066 цента, 84/84; слух, DI и хост открыты ([отчёт](iterations/20-sat.md))
- 🟡 `20-release` — освобождение голосов проверено офлайн; хост открыт ([отчёт](iterations/20-sat.md))
- 🟡 `20-multi-int` — Multivoicer на CREATIVE, место PRE или POST, паритет с сателлитом побитно, по умолчанию выключен; осталось: хост, слух ([отчёт](iterations/20-multi-int.md))
- 🟡 `20-voice-edit` — Свои настройки каждого голоса Multivoicer (R85)
- 🟡 `20-voice-time` — Расстройка и задержка каждого голоса Multivoicer (R89)
</details>

<details>
<summary><b>21 · Расширения</b> — 1/9 готово, 6 частично</summary>

- 🟡 `21-sub-block` — SUB подключён на PITCH, закрывается с GATE и STUDIO GATE, по умолчанию 0; осталось: хост, слух ([отчёт](iterations/21-sub-block.md))
- 🟡 `21-sub-oct` — замеры SUB с OCT готовы, DSP не менялся: на B01 при OCT и SUB 100 % запас −0,25 дБ, раздельные ручки оставить; осталось: слух ([отчёт](iterations/21-sub-oct.md))
- 🟡 `21-sag` — просадка около 1 дБ после пачки −6 dBFS, нынешнего каскада хватает, ручку не добавлять; DSP не менялся; осталось: слух ([отчёт](iterations/21-sag.md))
- ✅ `21-nfb` — сравнение усилителя на разных уровнях: форма Presence и Depth отличается, подгонка в `21-presence-shape` ([отчёт](iterations/21-nfb.md))
- ⬜ `21-amp-dynamics` — Реакция усилителя на игру
- 🟡 `21-presence-shape` — Presence и Depth у RHYTHM повторяют RST, расхождение до 0,56 дБ вместо 6,09 (R97); осталось: слух, хост ([отчёт](iterations/21-presence-shape.md))
- ⬜ `21-dual-chain` — две независимые ветви Amp/Cab с выравниванием, панорамой, mute/solo
- 🟡 `21-hm2` — HM-2 подключена в раскладке Studio, по умолчанию выключена; осталось: хост, слух; гармоники — `21-hm2-fit` ([отчёт](iterations/21-hm2.md))
- 🟡 `21-hm2-fit` — гармоники ближе к эталону: H3 38 → 20 из 240, H5 22 → 12 из 96, допуск 0,06 не достигнут, предел описан; осталось: слух, хост ([отчёт](iterations/21-hm2-fit.md))
</details>

<details>
<summary><b>22 · Поставка и M9</b> — 0/9 готово, 1 частично</summary>

- ⬜ `22-loopback` — физический loopback интерфейса (Live / HQ / bypass)
- ⬜ `22-ab` — слепое сравнение Gojira/BuzzRig в REAPER на DI A01–B02 и новых DI
- ⬜ `22-tone-benchmark` — Десять сценариев готового звука
- ⬜ `22-release` — тест 9 пакетов, форматов, миграций, лицензий и CPU
- ⬜ `22-host-sats` — сателлиты и вкладки в живом REAPER
- 🟡 `22-host-prep` — офлайн-часть готова: проекты, auval 11/11, чек-листы; осталось: прогон в REAPER ([отчёт](iterations/22-host-prep.md))
- ⬜ `22-listen` — прослушивание накопленных изменений
- ⬜ `22-vst3-sdk` — JUCE 8.0.18-security с VST3 SDK 3.8 под MIT: замена проверена в клоне, 0 правок, звук и параметры те же ([разведка](iterations/22-vst3-scout.md)); осталось: перейти в `main`, форматы, хост
- ⬜ `22-host-final` — повторная проверка в хосте и на слух после MVP
</details>

<details open>
<summary><b>23 · Новые функции (ТЗ 22.12.2026)</b> — 1/8 готово, 7 частично</summary>

- ✅ `23-autogain-core` — ядро LEARN 1670/1670, TSan чисто; подключение — `23-autogain` ([отчёт](iterations/23-autogain-core.md))
- 🟡 `23-autogain` — LEARN в верхней панели, 75/75, старый звук побитно; осталось: живое окно и хост ([отчёт](iterations/23-autogain.md))
- 🟡 `23-tremolo-core` — ядро 7100/7100; осталось: подключение, хост, слух ([отчёт](iterations/23-tremolo-core.md))
- 🟡 `23-tremolo` — подключён, страница 2 в POST-FX, 57/57, старый звук побитно; осталось: хост и слух ([отчёт](iterations/23-tremolo.md))
- 🟡 `23-trance-gate-core` — ядро 1026/1026; осталось: подключение, хост, слух ([отчёт](iterations/23-trance-gate-core.md))
- 🟡 `23-trance-gate` — подключён на PRE-FX, Tremolo точно по сетке, старый звук побитно; осталось: хост и слух ([отчёт](iterations/23-trance-gate.md))
- 🟡 `23-reverse-delay-core` — ядро 349/349; осталось: подключение, хвост в хосте, слух ([отчёт](iterations/23-reverse-delay-core.md))
- 🟡 `23-reverse-delay` — подключён, страница 2 в POST-FX, 71/71, старый звук побитно; осталось: хост и слух ([отчёт](iterations/23-reverse-delay.md))

</details>

<details open>
<summary><b>24 · MVP и выпуск 1.0</b> — 3/19 готово, 12 частично</summary>

- ✅ `24-midi-rt` — длинные MIDI-сообщения в аудиопотоке: 0 выделений, повреждённые CC отброшены ([отчёт](iterations/24-midi-rt.md))
- 🟡 `24-sections` — у PRE-FX, PITCH, DRIVE и MOD свои выключатели, старые проекты побитно; осталось: хост, слух ([отчёт](iterations/24-sections.md))
- 🟡 `24-limiter` — лимитер после OUTPUT с CEILING и GR, задержка 0, по умолчанию выключен; осталось: хост, слух ([отчёт](iterations/24-limiter.md))
- 🟡 `24-rig-ab` — RIG A / RIG B с NAM и IR, копирование, хранится в проекте; осталось: хост, слух паузы при переключении ([отчёт](iterations/24-rig-ab.md))
- 🟡 `24-presets` — 18 программ, не зависят друг от друга, громкость выровнена; осталось: хост, слух ([отчёт](iterations/24-presets.md))
- 🟡 `24-program-state` — номер программы и пометка изменений сохраняются с проектом и сторонами A/B, старые проекты — NO PROGRAM; осталось: хост ([отчёт](iterations/24-program-state.md))
- ⬜ `24-mvp` — Приёмка кандидата MVP владельцем
- 🟡 `24-relink` — ссылки на пропавшие NAM и IR не теряются при сохранении; список, поиск по папке и содержимому, обе стороны A/B; осталось: хост ([отчёт](iterations/24-relink.md))
- ✅ `24-simple` — SIMPLE / ADVANCED сделан и отменён владельцем (R60), убирает `24-simple-remove` ([отчёт](iterations/24-simple.md))
- 🟡 `24-simple-remove` — режим SIMPLE убран (R60); осталось: просмотр в хосте ([отчёт](iterations/24-simple-remove.md))
- 🟡 `24-lead` — BOOST: громкость, гейн и эхо для соло одной кнопкой, по умолчанию выключен, старые проекты побитно; осталось: хост, слух ([отчёт](iterations/24-lead.md))
- ⬜ `24-amp-levels` — Стереогромкость программ и запас CLEAN с BOOST
- ⬜ `24-boost-tails` — Раннее снятие BOOST на затухании
- ✅ `24-legacy-remove` — Убрать поддержку старых проектов (R96)
- ⬜ `24-bank` — Заводская библиотека 1.0
- 🟡 `24-rights` — реестр и уведомления готовы, поставка заблокирована; осталось: решение R20 ([отчёт](iterations/24-rights.md))
- 🟡 `24-notices` — тексты вложены во все 32 бандла и открываются кнопкой LICENSES; осталось: живое окно в хосте ([отчёт](iterations/24-notices.md))
- 🟡 `24-t3k-remove` — TONE3000 и сеть убраны, NAM и IR только с диска, старые проекты побитно; осталось: хост ([отчёт](iterations/24-t3k-remove.md))
- 🟡 `24-names` — названия заменены в интерфейсе, параметрах, программах, кабинетах и у сателлита Grit, старые проекты побитно прежние; осталось: хост ([отчёт](iterations/24-names.md))

</details>

<details open>
<summary><b>25 · Расширения 1.5</b> — 0/6 готово, 4 частично</summary>

- ⬜ `25-split` — Low/High Split для Dual Amp
- 🟡 `25-air` — Air Mix рядом с SUB, щелчок при включении исправлен, по умолчанию 0 %; осталось: хост, слух ([отчёт](iterations/25-air.md))
- ⬜ `25-swell` — Auto Swell: ядро есть, FAIL на легато не исправлен (S4, H1–H3); осталось: разметка ударов и легато, правка, подключение, хост, слух ([отчёт](iterations/25-swell.md))
- 🟡 `25-flanger` — Flanger в MOD между Phaser и Chorus, по умолчанию выключен; осталось: хост, слух ([отчёт](iterations/25-flanger.md))
- 🟡 `25-cloud` — Grain Cloud на CREATIVE после Radio; осталось: порядок Cloud и Radio, хост, слух ([отчёт](iterations/25-cloud.md))
- 🟡 `25-freeze` — CHORD HOLD после Cab, страница 3 POST-FX; осталось: хост, педаль, слух ([отчёт](iterations/25-freeze.md))

</details>

<details open>
<summary><b>26 · Прототипы 2.0</b> — 0/3 готово, 3 частично</summary>

- 🟡 `26-shift` — Прототип Frequency Shifter ([отчёт](iterations/26-shift.md))
- 🟡 `26-crush` — Bitcrusher на CREATIVE между Glitch и Radio, по умолчанию выключен; осталось: хост, слух, нужен ли в 1.0 ([отчёт](iterations/26-crush.md))
- 🟡 `26-formant` — Прототип формантного фильтра ([отчёт](iterations/26-formant.md))

</details>
