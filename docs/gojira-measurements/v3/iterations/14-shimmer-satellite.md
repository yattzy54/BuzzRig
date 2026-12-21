# 14-shimmer-satellite · сателлит Shimmer & Freeze (BuzzRigShimmer)

Дата 2026-12-22. База: `d24593d`. Статус: **PARTIAL**: плагин, редактор с Freeze, пресеты, состояние и DSP проверены офлайн; установка, хост и слух не проверялись.

## Сделано

- Цель `BuzzRigShimmer` (`cmake/satellites/Shimmer.cmake`): VST3, AU, Standalone; `BzOt` / `BzSh`, `com.BuzzOuter.BuzzRigShimmer`, имя `BuzzRig Shimmer`, `COPY_PLUGIN_AFTER_BUILD FALSE`. CLAP не подключён.
- `src/card/modules/ShimmerDesc.h`: параметры §4 (`pitch`, `decay`, `damping`, `duck`, `mix`, `freeze`, `bypass`), диапазоны и шаги как у `shimmer*` в BuzzRig.
- `src/satellite/ShimmerSatelliteProcessor.h`: общий `FdnShimmerReverb` (`Mode::Shimmer`) с тем же отображением аргументов, что в BuzzRig. PDC 0. Mono и stereo (вход = выход). Пресет JSON с атомарной валидацией, состояние APVTS; загрузка состояния сбрасывает сеть. DSP и BuzzRig не менялись.
- Tail: бесконечный при Freeze (без Bypass), иначе `1 + 1,5 × Decay` с (вместо фиксированных 30 с), в Bypass 0,01 с.
- `src/satellite/ShimmerSatelliteEditor.h`: пять ручек с единицами, кнопки Freeze и Bypass, индикация tail / FROZEN, Export/Import. Только `DesignTokens.h`.
- Тест `tests/buzzrig_shimmer_satellite_test.cpp`.

## Проверено

Сборка Release arm64 (Ninja), `buzzrig_shimmer_satellite_test DI_A01.wav`: **75/75**.

- Совпадение с BuzzRig: побитно, вход сателлита задержан на PDC BuzzRig (58 отсчётов). Синтетика и 12 с DI_A01, 48 кГц, блоки 64/512/1024 по 9 наборов (все интервалы, края Decay/Damping/Duck/Mix, Bypass), блок 1 — один набор; Freeze включается и отпускается по ходу.
- AUX Mix 100 %: первые 20 мс выхода равны нулю (прямого сигнала нет). Mix 0 и Bypass побитно прозрачны. Живой Bypass доходит до dry за ≤20 мс, старый хвост после возврата не звучит.
- Duck 100 %: wet при игре −17,89 dB, хвост 0,00 dB.
- Tail: по 18 случаев (6 интервалов × Damping 200/6500/14000) на Decay 0,2/1/4,5/15 с. Худший уход ниже −60 dB (окна 100 мс от самого громкого): 0,40 / 1,20 / 4,10 / 12,90 с при заявленных 1,30 / 2,50 / 7,75 / 23,50 с.
- M6, 48 кГц, Mix 100, Duck 0, Decay 4,5 с, импульс — декоррелированный шум 10 мс:

| Интервал | Onset, мс | RT60 (T20), с | RT60 125 Гц…8 кГц, с | Корр. L/R | Частота (L/R), центы | Freeze 60 с: дрейф / размах, dB |
|---|---|---|---|---|---|---|
| −12 | 51,0 | 4,02 | 4,53…2,99 | 0,00 | +10 / −10 | 0,03 / 0,41 |
| 0 | 51,0 | 4,10 | 4,54…2,86 | −0,04 | +50 / −10 | 0,09 / 0,52 |
| +5 | 51,0 | 3,97 | 4,31…3,25 | 0,00 | −20 / −10 | 0,04 / 0,45 |
| +7 | 51,0 | 3,97 | 4,28…3,34 | −0,01 | −10 / −10 | 0,02 / 0,41 |
| +12 | 51,0 | 3,96 | 4,23…3,46 | −0,01 | −20 / −10 | −0,01 / 0,42 |
| +24 | 51,0 | 3,95 | 4,34…3,47 | −0,01 | −20 / −10 | 0,05 / 0,43 |

- Freeze по всем интервалам: пик за 60 с не растёт более чем на 1 dB; отпускание затухает (ниже −150 dBFS через 9 с), повторный захват держится; сигнал, поданный в замороженную сеть, захват не меняет уровень сверх критерия. Freeze из тишины даёт нули. 44,1/96 кГц, +24: дрейф −0,09 / +0,11 dB.
- Non-realtime, блок 4096 == realtime, блок 512. `operator new` в `processBlock` сателлита: 0.
- Пресет: экспорт → импорт → экспорт без изменений; отклонены чужой module, выход за диапазон, неизвестный интервал, число вместо bool, версия 2, NaN, не JSON. Состояние: save → open → save побайтно.
- `BuzzRigShimmer_VST3`, `_AU`, `_Standalone` собраны (ad-hoc подпись, AU `BzOt`/`BzSh`). Редактор проверен по офлайн-снимку.

## Ограничения (поведение)

- Захваченный звук не сохраняется: его очищают Bypass, `reset()`, `prepareToPlay` (в том числе начало offline bounce) и загрузка состояния. Проект, сохранённый с Freeze = on, после открытия молчит в wet, пока Freeze не выключить и не захватить заново. Для bounce захват должен происходить во время рендера (автоматизацией).
- Bypass не оставляет затухающий хвост (как `shimmerOn` в BuzzRig), хотя «Контракт обработки» просит внутреннее затухание для эффектов времени.
- На AUX при Bypass на возврат идёт копия посыла (обычный dry).
- Интервал 0 st на левом канале находится на границе допуска ±50 центов.

## Не проверено

- `auval`, `pluginval`, сканирование, восстановление проекта, автоматизация и offline bounce в REAPER/другом хосте; перечитывает ли хост tail при переключении Freeze.
- Слух. Standalone не запускался. Диалоги Export/Import вручную не открывались.
- M6: ранние отражения, частоты повторов и сравнение с Gojira/Rabea отдельно не повторялись (выход побитно равен BuzzRig, сравнения в [14-shimmer](14-shimmer.md)).
- Из макета не сделаны спектр, A/B, список пресетов, Sync/Free, Dual, метры (в §4 для них нет параметров). CLAP, Windows/Linux.
- `BOARD.md`, `BACKLOG.md` и корневой `CMakeLists.txt` не менялись: для сборки нужно подключить `cmake/satellites/*.cmake`.

## Воспроизведение

В конец корневого `CMakeLists.txt`:

```cmake
file(GLOB sat_cmake CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/satellites/*.cmake")
foreach(f IN LISTS sat_cmake)
  include(${f})
endforeach()
```

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4 --target buzzrig_shimmer_satellite_test
./build/buzzrig_shimmer_satellite_test docs/archive/v2/ab-verification/work/in/DI_A01.wav
cmake --build build -j4 --target BuzzRigShimmer_VST3 BuzzRigShimmer_AU BuzzRigShimmer_Standalone
```
