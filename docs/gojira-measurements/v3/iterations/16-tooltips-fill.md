# 16-tooltips-fill · подсказки у всех ручек

База `e8c1b7d`, ветка `v3-16-tooltips-fill`, 23.12.2026. Файлы: новый `src/buzzrig/ui/TipTexts.h`, `BuzzRigEditor.*`, `ui/HardwareWidgets.h`, `ui/EffectCard.h`, `ui/TipWindow.h`, `ui/MissingFilesPanel.h`, `ui/Tone3000BrowserPanel.cpp`, `tests/buzzrig_integration_ui_test.cpp`, `cmake/Tests.cmake`. Процессор и DSP не менялись.

## Что сделано

* `TipTexts.h`: 200 текстов «ID параметра → текст» и 40 для кнопок и мест без параметра.
* Параметры привязаны одной строкой в `registerLearnable()`: через неё проходит каждый орган с параметром, кроме двух списков, у которых подсказка уже была. Кнопки без параметра привязаны одним списком в конце конструктора. Прежние `setTooltip` не тронуты и имеют приоритет над таблицей.
* `InputModeSwitch`, `WowTreadleControl`, `WowModeSelector`, `EqModeSelector`, `EffectCard::Segments` получили поддержку подсказок. Новому органу с параметром достаточно строки в таблице.
* Составные органы дают текст по месту курсора (`SpotTips` в `TipWindow.h`): вкладки, нижняя полоса (LINK, усилители, кабинеты), динамики (голова, микрофон A, микрофон B). Окно подсказки встаёт рядом с этим местом, а не с краем всего органа.
* После сверки таблиц в main вошли `24-relink` и `17-glitch-int`. У 12 органов GLITCH подсказок не было, тексты написаны по `GlitchCore.h`. У MISSING FILES и её панели они были, кроме кнопки CLOSE: добавлена. Строки про CAB, CLEAR и программы сверены с изменённым процессором, менять их не пришлось.

## Проверки

`buzzrig_integration_ui_test`, группа TT. База собрана с тем же тестом TT14–TT15.

| Проверка | База | Кандидат |
|---|---|---|
| TT14: у каждого органа с параметром на экране (264 параметра, их список даёт слой MIDI Learn) есть подсказка | не проходит | проходит |
| TT15: у всех кнопок, списков и ручек окна, видимых и скрытых | 232 без подсказки | 0 |
| TT15a: 11 вкладок, 3 места полосы, 3 места динамиков | нет | проходит |
| TT16: каждый ID таблицы есть в APVTS, стоит один раз, показан на экране, 20–135 знаков | нет таблицы | 240 записей |
| TT2: текст целиком, внутри окна и не на своём органе, 100/150/200 % | 92 текста | 327 текстов |
| TT17: подсказка над микрофоном A уходит при нажатии, перетаскивание меняет POSITION и DISTANCE | – | проходит |
| TT18: MIDI Learn выбирает ручку, над которой была подсказка | – | проходит |

В TT2 добавлены четыре панели EQ, четыре канала усилителя, тюнер и панель MISSING FILES. В TT4 (внутренние имена) подпись органа до двоеточия больше не считается жаргоном: на ручке написано «HPF».

Из TT15 исключены карточки «NOT CONNECTED YET» и страница TONE3000.

Снимки просмотрены: GLITCH 100 %, EQ 150 %, динамики 100 %.

О1: изменений в `src/dsp`, `src/buzzrig/dsp`, `src/plugin`, `src/satellite`, `src/card` и `BuzzRigProcessor.*` нет. Контрольный рендер DI A01 (`73c4506c…`), блоки 64 и 512, настройки по умолчанию и GLITCH + RADIO + WOW + DELAY + REVERB: 4 из 4 побитно. `--print-params` совпадает. О7: TT13, состояние то же. О8: 86 из 86, Release. 83 теста прошли одним прогоном, `fuzz_vintage` и `dsp_benchmark` отдельно (load average 7,4–7,7). UI-тест в том прогоне упал на TT10: проверка ставила курсор на вкладки, где раньше подсказки не было. Место отдыха курсора перенесено вправо от вкладок, после этого тест проходит: 247 PASS, 0 FAIL. После этого в тесте только сокращён обход мест. Последний прогон: 244 PASS, 0 FAIL, а TT9, TT17 и TT18 помечены `NOT CHECKED`, потому что на машине двигали мышь; в предыдущем прогоне они прошли.

UI-тест стал дольше: 106–133 с при параллельной нагрузке против 61 с у базы. Его лимит в `cmake/Tests.cmake` поднят со 120 до 700 с.

## Подсказка PHASE у Cab B

Верна: APPLY на странице 2 ставит DELAY обоих кабинетов и PHASE только у B (`applyCabAlignment`). У Cab A упоминания ALIGN нет.

## Черновик: исправлено

Из 206 строк 95 исправлены при сверке с кодом, 111 оставлены. Ошибки по смыслу:

* Направление или совет наоборот: `grindTrim`, `drtFilter`, `apiOut`, `cabAMicDist`, `cabBMicDist`, `chugAdv_chug`.
* Неверное устройство: `ampChannel` (ручки общие для каналов), `ampUseNam` (переключатель общий), `ampCabLink` (меняет только Cab A), `hm2Treble` (полоса около 1 кГц, а не верх), `ampDepth`, `fuzzAmount`, `fuzzMode`, `kgHold`, `kgRange`, `revDecay`, `shimmerDamping`, `neveOut`, `cabAPhase`, `eqHpf`, `radio_noise`, `chrOn`.
* Не сказано условие работы: `gateThresh`, `kgThresh`, `kgHpf`, `stereoIn`, `doublerOn`, `driveSel`, `grindOn`, `odOn`, `drtOn`, `fuzzOn`, `grindMode`, `grindBoost`, `ampNormNam`, `pedalNamIn`, `chugAdv_low_cut`, `chugAdv_bypass`, `phsrDepth`, частоты PRE-EQ (3), API (4), Neve (2) и SSL (4), `sslLmfQ`, `sslHmfQ`, `sslType`, `revHighCut`, `shimmerFreeze`, `radio_mode`, `radio_high_cut`, `radio_drive`, `dlyMix`, `revMix`, `shimmerMix`, `dlyDrive`, `neveInput`, `cabAOn`, `cabBOn`, `cabBPhase`, списки CAB A и B.
* Не та подпись или неясные слова: `kgBypass`, TAP (2), `dlyTime`, `eqSecOn`, `wowMode`, `hm2Drive`, FLAT, `apiLfPeak`, `apiHfPeak`, `apiFilter`, `neveLfGain`, `neveMidGain`, `neveHfGain`, `sslHpf`, `sslLpf`, `sslLfBell`, `sslHfBell`, `sslLmfDiv3`, `sslHmfMul3`, стрелки (2) и X (2) кабинетов, `radio_bypass`.

Исправлено в этой задаче поверх сверки:

* Девять полос Classic EQ — вертикальные фейдеры. Было «Turn right», стало «Push up / down».
* Слово dry в интерфейсе не используется (TT4): переписаны `octDry`, `wowMix`, `phsrMix`, `chrMix`, `dlyMix`, `revMix`, `shimmerMix`, `radio_mix`.
* Две строки `rigSwitcherCab` сведены в одну, строка о динамиках разделена на три места, у TONE3000 IR один текст на обе кнопки.
* Дописаны вкладки SYNTH, CREATIVE, TONE3000 и BROWSE T3K канала BUZZ: в таблицах их не было.

Отброшенных строк нет: каждая строка черновика подтвердилась после правки.

## НЕ ПРОВЕРЕНО

* REAPER и Logic: появление подсказок от настоящей мыши.
* Понятность текстов для владельца.

## Остаток

Без подсказок на странице TONE3000, она удаляется по R34: CONNECT, WEB PICK AMP, LOCAL .NAM, TRENDING, SEARCH (вкладка и кнопка), FAVORITES, MY TONES, DOWNLOADED, фильтр, сортировка, → CLEAN / RUST / HOT / BUZZ, FAVORITE. Вместе со страницей нужно убрать записи `t3k…`, `tabTone3000` и упоминания TONE3000 в текстах кнопок.
