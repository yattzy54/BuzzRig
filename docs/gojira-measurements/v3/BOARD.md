# BuzzRig v3 · Доска задач

Единственное место, где хранятся **статусы**. Описания задач — в [TASKS.md](TASKS.md), цифры и выводы — в `iterations/<ID>.md`, общее ТЗ — в [IMPLEMENTATION.md](IMPLEMENTATION.md).

**Статусы:** `✅ DONE` · `🟡 PARTIAL` · `🔄 IN_PROGRESS` · `➡️ NEXT` · `⬜ TODO` · `⛔ BLOCKED`

**Мониторинг** (из корня репозитория): `python3 docs/gojira-measurements/v3/board.py` — сводка, `show <ID>` — карточка, `set <ID> <статус>` — смена статуса, `check` — сверка с TASKS.md. Обзор ниже и счётчики этапов пересчитывает скрипт.

**Правило для агентов:** одна подзадача — одна короткая строка. Метрики и историю пиши в `iterations/<ID>.md`, а не в доску.

---

<!-- overview:begin (board.py sync, не править вручную) -->

**Всего 128** · ✅ 51 · 🟡 42 · 🔄 0 · ➡️ 3 · ⬜ 31 · ⛔ 1

## Сейчас в работе (0)

Пусто.

## Можно брать (25)

| ID | Задача |
|---|---|
| ➡️ [`11-ir-start`](TASKS.md) | IR кабинета готов с первого отсчёта |
| ➡️ [`16-sat-pdc`](TASKS.md) | уведомление о задержке в сателлитах |
| ➡️ [`06-modern-fit4`](TASKS.md) | динамика Fuzz Modern |
| ⬜ [`16-test-debt`](TASKS.md) | три известных падения тестов |
| ⬜ [`10-comp-connect`](TASKS.md) | компрессор в тракт |
| ⬜ [`10-eq-connect`](TASKS.md) | Pre-EQ в тракт |
| ⬜ [`12-palm-eq-detect`](TASKS.md) | детектор Palm EQ |
| ⬜ [`23-autogain`](TASKS.md) | автокалибровка входа |
| ⬜ [`23-tremolo`](TASKS.md) | Tremolo |
| ⬜ [`23-trance-gate`](TASKS.md) | Trance Gate |
| ⬜ [`23-reverse-delay`](TASKS.md) | Reverse Delay |
| ⬜ [`11-mir-cpu`](TASKS.md) | замер CPU мульти-IR |
| ⬜ [`11-cab-align`](TASKS.md) | авто-выравнивание фазы IR |
| ⬜ [`11-cln`](TASKS.md) | Clean против Gojira |
| ⬜ [`11-rust`](TASKS.md) | середина и верх Rust |
| ⬜ [`11-piezo`](TASKS.md) | Piezo отдельным путём |
| ⬜ [`15-radio-int`](TASKS.md) | Radio в BuzzRig |
| ⬜ [`17-glitch-int`](TASKS.md) | Glitch в BuzzRig |
| ⬜ [`18-tracker-latency`](TASKS.md) | быстрее определять начало ноты |
| ⬜ [`10-wow-fix`](TASKS.md) | клики WOW при быстрой педали |
| ⬜ [`09-hq-attack`](TASKS.md) | тихие атаки HQ |
| ⬜ [`09-live`](TASKS.md) | двойные атаки Live |
| 🟡 [`00d-tc09-full`](TASKS.md) | остаток TC-09 |
| ⬜ [`21-sub-oct`](TASKS.md) | Sub Mix с OCT, Sag и NFB |
| ⬜ [`21-hm2`](TASKS.md) | профиль Drive HM-2 |

## Нужен человек (5)

| ID | Задача | Ждёт |
|---|---|---|
| ⬜ [`22-host-sats`](TASKS.md) | прогон сателлитов и BuzzRig в REAPER | 11-ir-start, 16-sat-pdc |
| 🟡 [`00b-v4`](TASKS.md) | настоящий проект v4 | можно сейчас |
| ⬜ [`16-output`](TASKS.md) | OUTPUT на BUZZ | можно сейчас |
| ⬜ [`22-loopback`](TASKS.md) | аппаратная задержка | можно сейчас |
| ⬜ [`22-ab`](TASKS.md) | слепое сравнение с Gojira | 22-host-sats |

## Ждут зависимости или решения (6)

| ID | Задача | Ждёт |
|---|---|---|
| ⬜ [`11-mir-dsp`](TASKS.md) | слоты C–H и состояние | 11-mir-cpu, 11-ir-start |
| ⬜ [`11-mir-ui`](TASKS.md) | страница CAB и drag and drop | 11-mir-dsp! |
| ⬜ [`19-synth-int`](TASKS.md) | Guitar Synth в BuzzRig | 18-tracker! |
| ⬜ [`20-multi-int`](TASKS.md) | Multivoicer в BuzzRig | 18-tracker! |
| ⬜ [`21-dual-chain`](TASKS.md) | две ветви Amp/Cab | 11-cab-align! |
| ⬜ [`22-release`](TASKS.md) | финальный прогон | 22-host-sats, 16-sat-pdc, 11-ir-start |

## Заблокированы (1)

| ID | Задача |
|---|---|
| ⛔ [`12-eq-position`](TASKS.md) | выбор позиции EQ |

<!-- overview:end -->

---

## Дерево этапов и подзадач (00–22)

### P0 · сохранность сессий и первый комплект

<details open>
<summary><b>00 · База, фикстуры и замеры M0–M2</b> — 15/18 готово, 3 частично</summary>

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
  - 🟡 `00d-tc09-full` — 24/84 M1 PASS; осталось: затухание F0, восстановление −1 dB, слух ([отчёт](iterations/00d-tc09-full.md))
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
<summary><b>04 · Chug (Legacy / Advanced + Sub Mix)</b> — 7/10 готово, 3 частично</summary>

- `04-tc09` · диагностика детектора Thall (без правок DSP)
  - ✅ `04-tc09-c` — ошибка +6…+12 dB только на нотах −30 dBFS ([отчёт](iterations/04-tc09-c.md))
  - ✅ `04-tc09-d` — сравнение признака HP 226/840 ([отчёт](iterations/04-tc09-d.md))
  - ✅ `04-tc09-e` — уровень + нарастание над минимумом ([отчёт](iterations/04-tc09-e.md))
  - ✅ `04-tc09-f` — проверка фиксированной задержки Thall ≈11 мс ([отчёт](iterations/04-tc09-f.md))
  - ✅ `04-tc09-g` — изолированные синтетические щипки ([отчёт](iterations/04-tc09-g.md))
- ✅ `04-core` — общее ядро Legacy/Advanced, 31/31 Legacy побитно; M1 и слух открыты ([отчёт](iterations/04-core.md))
- 🟡 `04-sub-a` — голос −12 st + ФНЧ 125 Гц реализован; противофаза Sub исправлена в 04-sub-b, слепое сравнение открыто ([отчёт](iterations/04-sub-a.md))
- ✅ `04-sub-b` — сумма, 53/58/115 отсчётов, bypass, автоматизация 0→100→0 ([отчёт](iterations/04-sub-b.md))
- 🟡 `04-sub-c` — BuzzRig `chugAdv_*` + сателлит на одном DSP: 39/39 офлайн, Legacy побитно, PDC 53/58/115, CPU p99 23 %. Добавлены оверлей Chug Advanced в UI ([отчёт](iterations/04-sub-c-ui.md)), плагин `BuzzRig Chug` (VST3/AU/Standalone, 34/34, [отчёт](iterations/04-sub-c-satellite.md)), хвосты измерений ([моно/стерео/фикстуры PASS; щелчок при переключении движка и CPU на 96 кГц FAIL](iterations/04-sub-c-tails.md)), G3 v2 ([3 PASS, 3 FAIL](iterations/04-sub-c-g3.md)). Хост REAPER AU/VST3 (офлайн, `-newinst`): 67/78 PASS, `auval` сателлита PASS, 3 дефекта ([отчёт](iterations/04-sub-c-host.md)). Открыты: слух, воспроизведение в реальном времени, G1, вердикт G3, дефекты хоста (Sub>0 BuzzRig≠сателлит, PDC 0 в AU-сателлите, первая секунда), DSP-итерации по переключению движка и 96 кГц ([отчёт](iterations/04-sub-c.md), [ручные проверки](iterations/04-sub-c-manual.md))
- 🟡 `04-sat-fix` — три дефекта сателлита Chug из хоста разобраны и исправлены офлайн (chug satellite 42/42; shell 37/2 — устаревшие проверки порядка параметров); саб-голос Advanced при Sub > 0 изменил фазу; REAPER не проверен ([отчёт](iterations/04-sub-c-satellite-fix.md))
</details>

<details open>
<summary><b>05 · Pedal NAM</b> — 2/6 готово, 4 частично</summary>

- ✅ `05-nam-reset` — сброс NAM-ядра и ресемплеров ([отчёт](iterations/05-nam-reset.md))
- ✅ `05-nam-validate` — отклонение повреждённых моделей до публикации ([отчёт](iterations/05-nam-validate.md))
- 🟡 `05-pedal-nam` — отдельный слот Pedal NAM (`pedalNamOn/In/Out`, PEDAL_NAM в состоянии, PDC): тест 204/204, Legacy и старые сессии побитно 32/32, 0 аллокаций; PARTIAL: слуха, реальных моделей M2 и AU/VST3 ([отчёт](iterations/05-pedal-nam.md))
- 🟡 `05-routing-ux` — типы `pedal`/`amp`/`amp+cab`/`IR`, предложение отключить Cab + запоминание, канал только после успешной загрузки, WAV в слоте NAM отклоняется: тест 104/104 (база 26/30), S1 32/32 побитно, 0 аллокаций; PARTIAL: слух, живое окно, REAPER AU/VST3, глобальное запоминание ([отчёт](iterations/05-routing-ux.md))
- 🟡 `05-pedal-ui` — полоса Pedal NAM на странице Pre-FX (вкл., имя/ошибка, LOAD, BROWSE T3K, CLEAR, In/Out) и меню «LOAD FILE» с типом файла на странице Amp: тест редактора 34/34 (база 2/3), состояние при открытии редактора побитно, DSP не менялся; PARTIAL: слух, живое окно REAPER, AU/VST3, сеть TONE3000, диалог выбора файла ([отчёт](iterations/05-pedal-ui.md))
- 🟡 `05-amp-cab-choice` — кнопка `CAB: ASK/OFF/KEEP` на странице Amp (запомненный выбор Amp+Cab виден и меняется без нового диалога; DSP и состояние не менялись): тест 22/22 (база 1/2), routing 104/104, pedal-ui 34/34; PARTIAL: живое окно REAPER, меню, слух, AU/VST3, глобальное хранение — решение пользователя ([отчёт](iterations/05-amp-cab-choice.md))
</details>

<details open>
<summary><b>06 · Fuzz (Vintage / Modern)</b> — 0/5 готово, 4 частично</summary>

- 🟡 `06-vintage` — ядро `FuzzVintage.h`, 59/65 критериев PASS vs Rabea X; осталось: НЧ 40–63 Гц в ограничении (6 FAIL, малое превышение), слух, хост ([отчёт](iterations/06-vintage.md))
- 🟡 `06-modern` — режим Modern в `FuzzVintage.h` (кроссфейд режимов 15 мс, Vintage побитно прежний), 25/65 критериев PASS vs Rabea X Modern (база 3/65); осталось: Fuzz ≥ 75 %, Bass/Treble на малом сигнале и в зажатом состоянии, слух, хост ([отчёт](iterations/06-modern.md))
- 🟡 `06-modern-fit2` — Modern: низкоуровневый тракт `out = clip(u) − r(u) + CORR(r)` (глубина Bass/Treble зависит от уровня), экспоненциальный закон Bass/Treble, якоря Fuzz 6,25/18,75 %, ФНЧ 16 кГц: 60/65 критериев PASS vs Rabea X Modern (база 25/65), на новых положениях ручек 29/30 (база 10/30), Vintage побитно прежний, studio-drive 34/34, CPU Modern 0,70 → 1,31 %; осталось: V5.a/V8/V7.c/V2.b, treble0 малый 1,60, нечётные искажения тракта на −60 dBFS, слух, хост ([отчёт](iterations/06-modern-fit2.md))
- 🟡 `06-modern-fit3` — Modern: расширение усиления по огибающей в −60…−36 dBFS (нет при Fuzz ≤ 6 %), ошибка усиления зоны перехода на независимых частотах/положениях 1,57 → 1,01 дБ, V2.a 1,44 → 0,43, V8 3,48 → 3,05; 60/65 без изменений (V5.a, V8, V7.c, V2.b, treble0 малый FAIL), Vintage побитно прежний, CPU Modern 1,34 → 1,50 %; слух и хост не проверены ([отчёт](iterations/06-modern-fit3.md))
- ➡️ `06-modern-fit4` — динамика Modern, открытые V5.a/V8/V7.c/V2.b
</details>

<details open>
<summary><b>07 · Boost / Grind / OD / DRT</b> — 5/9 готово, 4 частично</summary>

- ✅ `07-s4` — сверка АЧХ S4 OD/DRT с Gojira X ([отчёт](iterations/07-s4.md))
- ✅ `07-drt-filter` — закон ручки Filter DRT ([отчёт](iterations/07-drt-filter.md))
- ✅ `07-drt-lf` — НЧ-закон DRT ([отчёт](iterations/07-drt-lf.md))
- ✅ `07-od-tone` — закон ручки Tone OD ([отчёт](iterations/07-od-tone.md))
- ✅ `07-od-drive-lf` — НЧ-закон OD при малом Drive ([отчёт](iterations/07-od-drive-lf.md))
- 🟡 `07-od-small-signal` — мягкое насыщение OD (диодная обратная связь, `odClipLaw`): цели 21/21 и hold-out 13/13; осталось: H2 на 1 кГц Drive 0, 2/32 на 44,1/96 кГц, слух, REAPER ([отчёт](iterations/07-od-small-signal.md))
- 🟡 `07-grind` — HPF + пик ~1,5 кГц + переключаемая сатурация + Pre-EQ
- 🟡 `07-studio-drive` — общий выбор OD/DRT/Grind/Fuzz с кроссфейдом 15 мс: S1–S12 PASS офлайн; нет органов в редакторе, слуха, AU/VST3 ([отчёт](iterations/07-studio-drive.md))
- 🟡 `07-sat` — плагин `BuzzRig Grind`: 57/57; хост и слух не проверены ([отчёт](iterations/07-grind-satellite.md))
</details>

### P1 · гитарный тракт

<details>
<summary><b>08 · Gate / Key-Input</b> — 5/6 готово, 1 частично</summary>

- ✅ `08-core` — независимый детектор и gain, синтетическая M3 ([отчёт](iterations/08-core.md))
- ✅ `08-key-host` — Studio Gate + External Key в процессоре, AU/VST3 в REAPER 10/10, PDC до отсчёта; Standalone-приложение и слух не проверены ([отчёт](iterations/08-key-host.md))
- ✅ `08-zuul-ref` — эталон Zuul снят: мягкий экспандер ≈2:1 без гистерезиса и ФВЧ, близок к Legacy; код не менялся, реальные DI и слух не проверены ([отчёт](iterations/08-zuul-ref.md))
- ✅ `08-gate-expander` — режим Expander у Studio Gate (`kgMode`, 2:1, мягкое колено, без гистерезиса): E0–E8 PASS, AU/VST3 в REAPER совпадают с рендерером; UI-селектор и слух не проверены ([отчёт](iterations/08-gate-expander.md))
- ✅ `08-gate-ui` — селектор Gate/Expander (`kgMode`), кнопка Studio Gate и индикатор Key (подключён / тишина / нет шины) в редакторе BuzzRig; звук побитно прежний, key_host 93/93, AU/VST3 в REAPER совпадают с рендерером; сателлита Gate нет, живое окно и слух не проверены ([отчёт](iterations/08-gate-ui.md))
- 🟡 `08-sat` — плагин `BuzzRig Gate` с шиной Key: 167/167; хост и слух не проверены ([отчёт](iterations/08-gate-satellite.md))
</details>

<details open>
<summary><b>09 · Transpose (PolyShift / BuzzRig)</b> — 2/7 готово, 3 частично</summary>

- `09-hq-stop` · хвост после жёсткого стопа
  - ✅ `09-hq-stop` — покадровый гейт опоры в `PolyPitchEngine` ([отчёт](iterations/09-hq-stop.md))
  - ✅ `09-hq-stop-ref` — сравнение с Gojira X ([отчёт](iterations/09-hq-stop-ref.md))
  - 🟡 `09-hq-stop-di` — ограничитель хвоста, Ultra +7 FAIL ([отчёт](iterations/09-hq-stop-di.md))
  - 🟡 `09-hq-stop-ultra` — опережение защиты атаки 15 мс, +7 st PASS при 48 кГц; остаются tier A и 44,1 кГц ([отчёт](iterations/09-hq-stop-ultra.md))
- ⬜ `09-hq-attack` — тихие атаки легато `tr_m12_A01`
- ⬜ `09-live` — двойные атаки `v1_dyn_+12`, `tr_p07_A06` и синтетика −12 st
- 🟡 `09-sat` — плагин `BuzzRig Transpose`: 76/76, паритет с BuzzRig 200/200; без `tonality`, хост и слух не проверены ([отчёт](iterations/09-transpose-satellite.md))
</details>

<details>
<summary><b>10 · Pre-FX</b> — 0/6 готово, 3 частично</summary>

- 🟡 `10-eq` — ядро Pre-EQ 38/38; осталось: параметры и подключение в процессор, хост ([отчёт](iterations/10-eq.md))
- 🟡 `10-comp` — ядро VCA/Opt 77/77, статика на 100 Гц 0,364 dB > 0,3, эталона нет; осталось: подключение, хост ([отчёт](iterations/10-comp.md))
- 🟡 `10-wow` — дефект: клики/провалы при быстром Pedal на блоках ≥512; осталось: `10-wow-fix`, живая запись ([отчёт](iterations/10-wow.md))
- ⬜ `10-wow-fix` — клики WOW при быстрой педали на блоках ≥512
- ⬜ `10-comp-connect` — компрессор в тракт и на PRE-FX
- ⬜ `10-eq-connect` — Pre-EQ в тракт и на PRE-FX
</details>

<details>
<summary><b>11 · Amp / Cab</b> — 0/8 готово</summary>

- ⬜ `11-cln` — сравнить Clean с Gojira на A03, B02 и независимом DI
- ⬜ `11-rust` — проверить середину и верх Rust на A04 и новом DI
- ⬜ `11-piezo` — Piezo отдельным путём и карта регуляторов Thall
- ⬜ `11-cab-align` — A/B слоты по 6 микрофонов, кросс-корреляция и сдвиг IR (тест 37 отсч.)
- ➡️ `11-ir-start` — IR кабинета готов с первого отсчёта
- ⬜ `11-mir-cpu` — замер CPU на 6–8 свёртках
- ⬜ `11-mir-dsp` — IR-слоты C–H и состояние
- ⬜ `11-mir-ui` — микшер слотов и drag and drop
</details>

<details>
<summary><b>12 · EQ и Palm EQ</b> — 0/4 готово, 2 частично</summary>

- 🟡 `12-palm-eq` — ядро и тест 44/44 готовы, критерий palm −2…−4 dB / аккорд <1 dB не выполнен устойчиво (отношение полоса/ВЧ не отделяет аккорд при −12 st); следующая `12-palm-eq-detect` ([отчёт](iterations/12-palm-eq.md))
- 🟡 `12-doubler` — `doublerLayout` Legacy/Studio, Doubler после Delay/Reverb, Legacy 24/24 побитно, D1–D12 PASS кроме D6 (блок-зависимость Amp/Cab, существующая); осталось: слух, REAPER AU/VST3, органы в редакторе ([отчёт](iterations/12-doubler.md))
- ⛔ `12-eq-position` — выбор позиции EQ (ждёт решения R1)
- ⬜ `12-palm-eq-detect` — разделить palm mute и открытый аккорд
</details>

<details>
<summary><b>13 · Пространство (Delay / Reverb / Duck)</b> — 0/3 готово, 3 частично</summary>

- 🟡 `13-duck` — Delay wet-only 0…18 dB, 5/200 мс, Legacy побитно; открыты слух и хост ([отчёт](iterations/13-duck.md))
- 🟡 `13-fdn` — Room/Hall/Plate + WetDucker, M6 и Legacy PASS; слух, коммерческие режимы и хост открыты ([отчёт](iterations/13-fdn.md))
- 🟡 `13-glide` — точность Time 6/12 → 12/12, REAPER AU/VST3 при 64/512: −10 → 0 отсчётов, zipper 6/6, ValhallaDelay измерен; открыты слух быстрых переходов, Gojira X и M9 ([отчёт](iterations/13-glide.md))
</details>

<details>
<summary><b>14 · Shimmer & Freeze</b> — 1/3 готово, 2 частично</summary>

- ✅ `14-shimmer` — отдельный FDN, 12/12 pitch, RT60 при Decay 15 с 4,67 → 12,74 с, 25/25 postfx, Legacy побитно; слух, хост и UI открыты ([отчёт](iterations/14-shimmer.md))
- 🟡 `14-freeze` — 60 с: дрейф ≤0,63 dB (24 отложенных ≤0,54), AUX 100 % изолирован, 28/28 postfx; открыты хост, слух, кнопка в редакторе ([отчёт](iterations/14-freeze.md))
- 🟡 `14-sat` — плагин `BuzzRig Shimmer` с кнопкой Freeze: 75/75; хост и слух не проверены ([отчёт](iterations/14-shimmer-satellite.md))
</details>

<details>
<summary><b>15 · Radio / Lo-Fi</b> — 1/3 готово, 1 частично</summary>

- ✅ `15-core` — ядро HPF → сатурация (ADAA 2×) → LPF → Mono → шум → Mix, A1–A9 PASS; Thall Lo-Fi — только фильтр, Δ 1,48 dB; слух, барабаны/вокал и хост открыты ([отчёт](iterations/15-core.md))
- 🟡 `15-sat` — плагин `BuzzRig Radio`: 64/64; хост и слух не проверены ([отчёт](iterations/15-radio-satellite.md))
- ⬜ `15-radio-int` — Radio в BuzzRig
</details>

<details>
<summary><b>16 · Интеграция и UI</b> — 0/4 готово, 1 частично</summary>

- 🟡 `16-tabs` — 8 вкладок, CPU/PDC/OS, пресеты, MIDI Learn: 77/77, звук бит-в-бит; хост и живое окно не проверены ([отчёт](iterations/16-tabs.md))
- ⬜ `16-output` — проверка OUTPUT на узкой полосе BUZZ в AU/VST3 при 100/150/200%
- ➡️ `16-sat-pdc` — уведомление о задержке в сателлитах
- ⬜ `16-test-debt` — три известных падения тестов
</details>

### P2 · творческие функции, расширения и поставка

<details>
<summary><b>17 · Glitch / Stutter</b> — 0/3 готово, 2 частично</summary>

- 🟡 `17-stutter` — Stutter/Texture: сателлит `BuzzRig Glitch`, 79/79; в BuzzRig не подключён, хост и слух открыты ([отчёт](iterations/17-sat.md))
- 🟡 `17-laser` — Laser по временной огибающей шага, pitch(t) ≤13 центов; слух открыт ([отчёт](iterations/17-sat.md))
- ⬜ `17-glitch-int` — Glitch в BuzzRig
</details>

<details>
<summary><b>18 · Анализ нот</b> — 0/2 готово, 1 частично</summary>

- 🟡 `18-tracker` — `NoteTracker`: синтетика M8 PASS; на DI p95 начала 228 мс, нет ручной разметки ([отчёт](iterations/18-tracker.md))
- ⬜ `18-tracker-latency` — p95 начала ноты ≤60 мс
</details>

<details>
<summary><b>19 · Guitar Synth / Overlord</b> — 0/4 готово, 3 частично</summary>

- 🟡 `19-mono` — Mono в сателлите `BuzzRig Synth`, 920/920; реальный DI и хост открыты ([отчёт](iterations/19-sat.md))
- 🟡 `19-arp` — Arp по 1/8 от MIDI-нот; хост открыт ([отчёт](iterations/19-sat.md))
- 🟡 `19-poly` — аудио Poly ≥99,4 % на синтетике, октавные двузвучия не распознаются; реальный DI открыт ([отчёт](iterations/19-sat.md))
- ⬜ `19-synth-int` — Guitar Synth в BuzzRig
</details>

<details>
<summary><b>20 · Multivoicer / Harmonizer</b> — 0/3 готово, 2 частично</summary>

- 🟡 `20-voices` — сателлит `BuzzRig Multivoicer`, M8 ≤0,066 цента, 84/84; слух, DI и хост открыты ([отчёт](iterations/20-sat.md))
- 🟡 `20-release` — освобождение голосов проверено офлайн; хост открыт ([отчёт](iterations/20-sat.md))
- ⬜ `20-multi-int` — Multivoicer в BuzzRig
</details>

<details>
<summary><b>21 · Расширения</b> — 0/3 готово</summary>

- ⬜ `21-sub-oct` — совместная работа `Sub Mix` с OCT, Sag и NFB
- ⬜ `21-dual-chain` — две независимые ветви Amp/Cab с выравниванием, панорамой, mute/solo
- ⬜ `21-hm2` — дополнительный профиль Drive HM-2
</details>

<details>
<summary><b>22 · Поставка и M9</b> — 0/4 готово</summary>

- ⬜ `22-loopback` — физический loopback интерфейса (Live / HQ / bypass)
- ⬜ `22-ab` — слепое сравнение Gojira/BuzzRig в REAPER на DI A01–B02 и новых DI
- ⬜ `22-release` — тест 9 пакетов, форматов, миграций, лицензий и CPU
- ⬜ `22-host-sats` — прогон сателлитов и вкладок в REAPER
</details>

<details open>
<summary><b>23 · Новые функции (ТЗ 22.12.2026)</b> — 0/4 готово</summary>

- ⬜ `23-autogain` — LEARN: автокалибровка входного трима
- ⬜ `23-tremolo` — Standard / Harmonic / Stereo
- ⬜ `23-trance-gate` — шаговый гейт с синком
- ⬜ `23-reverse-delay` — две головки с кроссфейдом

</details>
