# 22-host-prep · офлайн-подготовка проверки в хосте

22.12.2026, обновлено 23.12.2026 после переустановки из `b98accc`. Ветка `v3-22-host-refresh`. Код плагинов, тесты, доска и карточки не менялись. REAPER не запускался, плагины не собирались и не устанавливались.

**Итог.** Установленные бандлы целы и собраны из того кода, который сейчас в `main`; `auval` 11 из 11. Старые состояния BuzzRig новая сборка принимает, адреса параметров для автоматизации не сдвинулись. Проекты и чек-листы готовы. **Открываются ли проекты в REAPER, НЕ ПРОВЕРЕНО**: прогон в хосте ждёт разрешения владельца.

| Файл в [`22-host/`](22-host/) | Назначение |
|---|---|
| `make_projects.py`, `plugins.json` | Генератор четырёх проектов: `listen` и `pdc`, AU и VST3 |
| `check_rpp.py` | Офлайн-проверка проектов |
| `check_bundles.py` | Проверка установленных бандлов, только чтение |
| `check_upgrade.py` | Принимает ли новая установка состояния прежней |
| `au_probe.mm`, `refresh_plugins.py` | Проба установленных AU без хоста, обновление `plugins.json` |
| [`22-host-sats.md`](22-host/22-host-sats.md), [`22-listen.md`](22-host/22-listen.md) | Чек-листы для владельца |

Критерии записаны в шапках `check_bundles.py` и `check_rpp.py` до первого запуска.

## Установленные плагины

Снято 2026-12-23 00:05:43, `main` = `b98accc`, плагинов в CMake: 11

| Бандл | Версия | Архитектура | Собран | SHA-256 | Подпись | = build-install | Код совпадает с коммитами main |
|---|---|---|---|---|---|---|---|
| PolyShift AU | 1.0.0 | arm64 | 22.12 19:52:21 | `c6bf7f746dc0` | PASS | PASS | 3f29267…b98accc (12 файлов) |
| BuzzRig AU | 1.0.0 | arm64 | 23.12 00:03:30 | `720005a3134b` | PASS | PASS | b98accc…b98accc (91 файлов) |
| BuzzRig Chug AU | 1.0.0 | arm64 | 22.12 19:52:40 | `297264b74aa3` | PASS | PASS | 7c033f9…b98accc (37 файлов) |
| BuzzRig Glitch AU | 1.0.0 | arm64 | 22.12 19:52:41 | `b930222af0da` | PASS | PASS | 3f29267…b98accc (35 файлов) |
| BuzzRig Multivoicer AU | 1.0.0 | arm64 | 22.12 19:52:41 | `f0bcd1a111e6` | PASS | PASS | 3f29267…b98accc (37 файлов) |
| BuzzRig Synth AU | 1.0.0 | arm64 | 22.12 19:52:41 | `b321c4aba235` | PASS | PASS | 3f29267…b98accc (37 файлов) |
| BuzzRig Gate AU | 1.0.0 | arm64 | 22.12 19:52:41 | `ee9b92a73572` | PASS | PASS | 3f29267…b98accc (36 файлов) |
| BuzzRig Grind AU | 1.0.0 | arm64 | 22.12 19:52:41 | `a1adbaac1f32` | PASS | PASS | 3f29267…b98accc (37 файлов) |
| BuzzRig Radio AU | 1.0.0 | arm64 | 22.12 19:52:41 | `aefc320adc2b` | PASS | PASS | 3f29267…b98accc (35 файлов) |
| BuzzRig Shimmer AU | 1.0.0 | arm64 | 22.12 19:52:41 | `ea4d20542ddd` | PASS | PASS | 3f29267…b98accc (37 файлов) |
| BuzzRig Transpose AU | 1.0.0 | arm64 | 22.12 19:52:41 | `92d671119325` | PASS | PASS | 3f29267…b98accc (36 файлов) |
| PolyShift VST3 | 1.0.0 | arm64 | 22.12 19:52:21 | `c0e0a5143367` | PASS | PASS | 3f29267…b98accc (12 файлов) |
| BuzzRig VST3 | 1.0.0 | arm64 | 23.12 00:03:30 | `84fd6f03db00` | PASS | PASS | b98accc…b98accc (91 файлов) |
| BuzzRig Chug VST3 | 1.0.0 | arm64 | 22.12 19:52:41 | `ea503586a751` | PASS | PASS | 7c033f9…b98accc (37 файлов) |
| BuzzRig Glitch VST3 | 1.0.0 | arm64 | 22.12 19:52:41 | `6c827a8d5e2a` | PASS | PASS | 3f29267…b98accc (35 файлов) |
| BuzzRig Multivoicer VST3 | 1.0.0 | arm64 | 22.12 19:52:42 | `b6389646b59d` | PASS | PASS | 3f29267…b98accc (37 файлов) |
| BuzzRig Synth VST3 | 1.0.0 | arm64 | 22.12 19:52:42 | `29e55302ec21` | PASS | PASS | 3f29267…b98accc (37 файлов) |
| BuzzRig Gate VST3 | 1.0.0 | arm64 | 22.12 19:52:41 | `acf8ad035544` | PASS | PASS | 3f29267…b98accc (36 файлов) |
| BuzzRig Grind VST3 | 1.0.0 | arm64 | 22.12 19:52:42 | `3c0a977cca3d` | PASS | PASS | 3f29267…b98accc (37 файлов) |
| BuzzRig Radio VST3 | 1.0.0 | arm64 | 22.12 19:52:42 | `5cc0e4c71cb3` | PASS | PASS | 3f29267…b98accc (35 файлов) |
| BuzzRig Shimmer VST3 | 1.0.0 | arm64 | 22.12 19:52:42 | `a796b231434e` | PASS | PASS | 3f29267…b98accc (37 файлов) |
| BuzzRig Transpose VST3 | 1.0.0 | arm64 | 22.12 19:52:42 | `955e2580fcd4` | PASS | PASS | 3f29267…b98accc (36 файлов) |
| BuzzRig Standalone | 1.0.0 | arm64 | 23.12 00:03:32 | `adacfcf4f9f7` | PASS | PASS | b98accc…b98accc (91 файлов) |

| AU | Код | auval |
|---|---|---|
| PolyShift | `aufx PShf BzOt` | PASS (0 с, предупреждений 0) |
| BuzzRig | `aufx BzRg BzOt` | PASS (1 с, предупреждений 1) |
| BuzzRig Chug | `aufx BzCh BzOt` | PASS (0 с, предупреждений 0) |
| BuzzRig Glitch | `aufx BzGl BzOt` | PASS (0 с, предупреждений 0) |
| BuzzRig Multivoicer | `aumf BzMv BzOt` | PASS (0 с, предупреждений 0) |
| BuzzRig Synth | `aumf BzSy BzOt` | PASS (0 с, предупреждений 0) |
| BuzzRig Gate | `aufx BzGt BzOt` | PASS (0 с, предупреждений 0) |
| BuzzRig Grind | `aufx BzGr BzOt` | PASS (0 с, предупреждений 0) |
| BuzzRig Radio | `aufx BzRd BzOt` | PASS (0 с, предупреждений 0) |
| BuzzRig Shimmer | `aufx BzSh BzOt` | PASS (0 с, предупреждений 0) |
| BuzzRig Transpose | `aufx BzTr BzOt` | PASS (0 с, предупреждений 0) |

auval: 11 из 11

SHA-256 — первые 12 знаков. Подпись ad hoc, проверка `--deep --strict`. Единственное предупреждение `auval` у BuzzRig: он принимает MIDI, но имеет тип `aufx`, а не `aumf`. Приходит ли MIDI в AU внутри REAPER, проверяет пункт 3.7 чек-листа. Менять тип нельзя без потери старых проектов: он входит в адрес AU.

**Коммит сборки в бандл не записан.** Скрипт установки его не сохраняет, версия у всех 1.0.0. Соответствие выведено так: установленный файл равен файлу в `build-install` (SHA-256) → журнал зависимостей ninja даёт список исходников → их содержимое на диске не новее объектных файлов и равно содержимому в коммитах. Диапазон в таблице — все коммиты `main` с одинаковым кодом этого плагина:

* BuzzRig: `b98accc`. Файл `DualCabIR` входит в сборку, поэтому диапазон — один коммит;
* Chug: `7c033f9` (`04-chug-switch`) и новее; остальные: `3f29267` (`24-notices`) и новее. Их код переустановка не изменила, бинарники прежние.

Сторонние библиотеки и файлы CMake сверка не охватывает. Контроль 22.12: с `--ref ff19d74` (до `accf336`) прежний BuzzRig получал «НЕ ПОДТВЕРЖДЁН».

Предложение: пусть `install_plugins.sh` после установки пишет `git rev-parse HEAD` и SHA-256 бандлов в файл рядом с `build-install`. В самом бандле это потребует правки до подписи.

## Обновление с 247 до 263 параметров

`check_upgrade.py`, прежний `plugins.json` из `b37d0e9` против установленных AU. PASS по всем строкам.

| Проверка | Результат |
|---|---|
| U1 хеш, имя, индекс AU и VST3 у старых параметров | 247 из 247 у BuzzRig и 88 из 88 у остальных на месте; 16 новых стоят после них, 247–262 |
| U2 старые состояния: по умолчанию у 11 плагинов; у BuzzRig ещё «Pitch Section» выключен, «Pre-FX Section» выключен, все выключатели сняты | старые значения равны точно, новые встали по умолчанию |
| U3 задержка | прежняя |

Индексы VST3 взяты из `--print-params` рендерера `ced1f459…` (263 параметра, набор ID совпал с установленным AU), первые 247 строк равны прежним. Индексы AU сняты с установленного плагина. Звук здесь не сравнивался: это сделано в `24-sections` и `10-eq-connect`.

## Проекты

Лежат в `/Volumes/yattzy/ReaperProjects/Pitch-listening/22-host/`, вне Git, 14 МБ. SHA-256: `listen-AU` `bd8bd677f6ef`, `listen-VST3` `97d17d98694f`, `pdc-AU` `eb7d8426dcc7`, `pdc-VST3` `fcfd646c40be`.

`listen`: 24 дорожки с плагинами (12 BuzzRig, из них 4 для общих выключателей секций, 9 сателлитов с двумя входами у Synth и Multivoicer, PolyShift), сухие дорожки, ключ для Gate, MIDI-аккорды, 12 линий автоматизации, темп 120. `pdc`: 15 состояний, импульс через прозрачный плагин минус сухой импульс, первый щелчок контрольный.

Чанки собраны по раскладке, которую REAPER 7.86 сам записал в проектах `04-sub-c-host`, `08-key-host`, `10-wow-host` и ещё одного прогона 21.12. Состояния сняты с установленных AU.

| Проверка | Результат |
|---|---|
| C1 структура, файлы, посылы, GUID | PASS, 4 из 4 |
| C2 блоки и ключи есть в прежних рабочих проектах | PASS для 198 из 204; без образца только блок MIDI |
| C3 наш писатель повторяет чанки REAPER | PASS: VST3 90 побайтно (у двух в последней строке ещё имя пресета, его не пишем); AU 105, совпали заголовок, хвост и состояние |
| C4 огибающие: хеш, имя, индекс параметра | PASS, 24 из 24 |
| C5 установленные AU приняли состояния из проектов | PASS, 39 из 39, отклонение 0 |
| C6 измеренная задержка AU равна заявленной, 48 кГц | PASS, 15 из 15; вне импульса 0 |

Задержки, отсчётов: BuzzRig Live 58, HQ 1023, HQ+WOW+OCT 1139, Studio Drive 62; Chug 58, Transpose 58 и 1023, Multivoicer 511, PolyShift 767, остальные 0.

Контроль: проект без закрывающей скобки, с чужим индексом огибающей и посылом на несуществующую дорожку даёт FAIL.

Вход: `DI_A01.wav` `73c4506cd9b2`, `DI_B01.wav` `ec0a8abe24f7`.

## НЕ ПРОВЕРЕНО

* REAPER открывает проекты; состояние принимают VST3; чанки девяти плагинов, кроме BuzzRig и Chug (образцов от REAPER нет); блок MIDI; PolyShift в поле программы VST3.
* Индексы огибающих у девяти плагинов выведены по правилу, подтверждённому на BuzzRig и Chug.
* PDC в графе хоста, save/reopen, рендер, автоматизация, слух.

## Чек-листы

Разделы «Новое в BuzzRig с 23.12.2026»: независимые выключатели секций со сценарием PAIR OFF, лимитер, Pre-EQ, плавное включение Cab A и B. Два вопроса владельцу: понятны ли кнопки секций и удобно ли, что заводской пресет выключает лимитер.

Состав сверен с бинарником и кодом. Есть `secPreFxOn`…`secModOn`, `limOn`, `preEqOn`, `PAIR OFF`. Плавный переход Cab — в `DualCabIR.cpp`, он в сборке. Не подключены, строк в бинарнике нет: `IrAlign`, `Hm2Drive`, `SpectralFreeze`, `AutoSwell`, `SubBlock`, `Flanger`. Слоты IR C–F есть в `DualCabIR`, но процессор их не использует и параметров у них нет.

В `22-listen.md` первыми стоят слепые пары: они готовы и не требуют REAPER.

Сравнения внутри плагина не слепые и по громкости не выровнены: карточка `22-listen` требует ±0,2 дБ и скрытый порядок. Готовые слепые наборы есть только для `11-cln`, `11-rust`, `09-hq-retouch`, `06-modern-fit4` и `09-live`.

## Повтор

```sh
R=/Volumes/yattzy/ReaperProjects/Pitch; H=docs/gojira-measurements/v3/iterations/22-host
python3 -I $H/check_bundles.py --repo $R --auval --timeout 120 --log-dir <каталог>
clang++ -std=c++20 -O1 -fobjc-arc $H/au_probe.mm -framework Cocoa -framework AudioToolbox -o au_probe
python3 -I $H/refresh_plugins.py ./au_probe <buzzrig_render того же кода>    # после каждой переустановки
python3 -I $H/check_upgrade.py ./au_probe <прежний plugins.json>
python3 -I $H/make_projects.py --di DI_A01.wav --di-low DI_B01.wav --out <новый каталог вне git>
python3 -I $H/check_rpp.py <каталог> --probe ./au_probe --ref <прежние проекты>.rpp
```

Образцы для `--ref` лежат только во временных каталогах прошлых сессий. Без них C2 и C3 не повторить.

## Что осталось

1. Прогон в отдельном процессе REAPER (`-newinst`) после разрешения владельца: открыть четыре проекта, снять PDC, save/reopen, рендер `pdc` и сверка с тишиной.
2. После следующей переустановки: `check_bundles.py`, `refresh_plugins.py`, `check_upgrade.py`, новые проекты, перенос строк из «Ещё не установлено».
3. Слепые пары с равной громкостью для OD/DRT, Grind, Gate, реверберации, Doubler и Chug.
