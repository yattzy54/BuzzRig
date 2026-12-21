# 15-radio-satellite · сателлит Radio / Lo-Fi (BuzzRigRadio)

Дата 2026-12-22. База `5e2b457`, зависимость 15-core. Статус: **PARTIAL**: плагин собран и проверен офлайн, хост и слух не проверены.

## Сделано

- `cmake/satellites/Radio.cmake`: цель `BuzzRigRadio` (VST3, AU, Standalone; `BzOt`/`BzRd`, `com.BuzzOuter.BuzzRigRadio`, `COPY_PLUGIN_AFTER_BUILD FALSE`, без CLAP) и тест `buzzrig_radio_satellite_test`. Корневой `CMakeLists.txt` не менялся: этот файл подключается строками `file(GLOB … cmake/satellites/*.cmake)` + `include`, которые добавляются при интеграции.
- `src/card/modules/RadioDesc.h`: карточка `radio` по таблице §4 (`low_cut`, `high_cut`, `drive`, `mode`, `mono`, `noise`, `mix`, `bypass`). Ключи enum взяты из ядра (`tube/transistor/telephone`, `off/low/high`). Для срезов skew 0,4 и 0,5, шаг всех float 1.
- `src/satellite/RadioSatellite{Processor.h,Editor.h,Plugin.cpp}`: обёртка над `RadioLoFi` без копии алгоритма; `RadioLoFi.h` не менялся. Шины mono/stereo, PDC 0, bypass хоста связан с параметром `bypass`, пресеты JSON с атомарной проверкой, состояние APVTS/XML.
- Индикация ограничения: полоса между действующими срезами, подпись действующих частот и красная надпись `HIGH CUT LIMITED (set …)`, рамка дисплея и заголовок High Cut красные. Значения считает отдельный экземпляр ядра в потоке сообщений, правило 1,1 × low_cut не дублируется, аудиоэкземпляр из UI не читается.
- Значения float перед передачей в DSP округляются до целого: после skew-преобразования JUCE заводское значение было 419,99997 вместо 420.

## Проверки

Release arm64, Ninja. `buzzrig_radio_satellite_test`: 64/64. `buzzrig_radio_test` (ядро): `ALL CHECKS PASSED`. Собраны `BuzzRigRadio_VST3`, `_AU`, `_Standalone`. Вид редактора проверен по PNG из теста (`buzzrig_radio_satellite_test out.png`).

| Проверка | Результат |
|---|---|
| Совпадение с ядром | Побитно: 44,1/48/96 кГц, mono и stereo, 6 наборов параметров, блоки 1/17/64/512/4096; 2000 блоков случайной автоматизации по 64 |
| Состояние и JSON | Save → open → save и export → import → export побайтно; восстановленный экземпляр рендерит побитно так же; чужой module, старшая версия, вне диапазона, неверный тип, неизвестный ключ, NaN отклоняются без изменений |
| M7: срезы и наклон (48 кГц, линейный режим, через процессор) | 420,001/2799,99 и 80,000/8000,00 Гц; HPF 18,06 дБ/окт; LPF 20,0 дБ/окт на 4–8 кГц при срезе 1 кГц (билинейное преобразование); полоса −0,001 дБ |
| M7: гармоники (500 Гц, −18 dBFS, Drive 0 → 100) | THD −145 дБ при Drive 0. При 100: Tube −10,5 дБ (H2 −26,5, H3 −11,5), Transistor −11,4 (H2 −158,5, H3 −12,3), Telephone −7,9 (H2 −34,5, H3 −9,7) |
| M7: шум | Off: точная тишина; Low −66,8, High −47,6 dBFS rms; корреляция stereo −0,001, Mono 1,000; при bypass 0, после включения bypass затухает до точного нуля |
| M7: Mono при Mix 100 | L = R побитно для трёх цветов (корреляция входа −0,003). Антифаза при входе −14 dBFS: Transistor −240, Tube −39,4, Telephone −37,6 dBFS (чётные гармоники, сатурация стоит до суммирования по ТЗ) |
| Bypass, Mix 0 | Побитно равны входу |
| Барабанная шина и вокал | Только синтетика: конечный выход, пики не выше −13,7 и −11,4 dBFS |
| Аллокации | 0 вызовов `operator new` в `processBlock` (прямые `malloc` не считаются) |

## Не проверено

- AU/VST3 в REAPER или другом хосте, `auval` (плагин не устанавливался), `pluginval` (не найден), запуск Standalone, диалоги EXPORT/IMPORT.
- Прослушивание; настоящие барабанная шина и вокал (M7 требует их, синтетика это не заменяет).
- CLAP, Windows/Linux, p99 CPU внутри callback.
- Из макета `lofi.jpeg` не сделаны: меню заводских пресетов, стрелочные индикаторы Drive/Out. Акцент циановый из `DesignTokens.h`, а не оранжевый.
- Интеграция Radio в BuzzRig (параметры, граф после Glitch, вкладка CREATIVE) не входит в задачу. `BOARD.md` не менялся.
- Wet отстаёт от dry на 1–2 отсчёта (allpass-оверсэмплер ядра, см. 15-core); хосту сообщается 0.

## Воспроизведение

```sh
# после подключения cmake/satellites/*.cmake в конце корневого CMakeLists.txt
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target buzzrig_radio_satellite_test buzzrig_radio_test BuzzRigRadio_VST3 BuzzRigRadio_AU BuzzRigRadio_Standalone
./build/buzzrig_radio_satellite_test
./build/buzzrig_radio_test
```
