# 04-chug-meter · показание нижней ветви и центра Focus

Codex, be72ca7, 24.12.2026. **Partial, только прототип на ядре.**
Для интеграции нужна открытая задача 16-ui-gate. В рабочей копии одновременно
заняты BuzzRigEditor, BuzzRigProcessor и интеграционный тест (06-fuzz-controls).
В установленном интерфейсе подсветка Advanced при Legacy 0 пока не исправлена.

[Скрипт](04-chug-meter.py) добавляет метод в одноразовую копию заголовка.
[Тест](04-chug-meter.cpp) компилирует неизменённый ChugShaper.cpp с этим
заголовком. После сборки buzzrig_chug_shell_test в Ninja Release из корня
запустить `python3 docs/gojira-measurements/v3/iterations/04-chug-meter.py build-orch-m3`.

Положительное ослабление равно −20 log10 минимального lowGain используемых
каналов. Значения ниже 0,005 дБ округлены до нуля. Баллистику даёт сама
огибающая DSP по отсчётам без дополнительного сглаживания на вызов.
Меряем команду фильтра до добавочной задержки. В конце обхода показание
нулевое. Во время перехода измеряется ветвь до смешивания с dry.
Это не уровень всего выхода. Изменение Trim и Low Cut не меняет показание.

На одиночном импульсе 0,8 при 100 % сравнивались показания на последнем
отсчёте каждого блока с обработкой по одному отсчёту, включая последний
неполный блок. Оба движка, 64/256/511/1024, 24 из 24 комбинаций прошли.
Аудио побитно совпало между размерами блока. Это сравнение внутри прототипа.

| кГц | Макс. ошибка Legacy / Advanced, дБ | Макс. задержка регистрации спада ниже 0,05 дБ, отсчёты |
|---|---:|---:|
| 44,1 | 0,00488 / 0,00440 | 203 / 127 |
| 48 | 0,00467 / 0,00461 | 138 / 145 |
| 96 | 0,00492 / 0,00485 | 988 / 1002 |

Отставание всегда меньше одного блока. Отдельно прошли reset, 0 и 100 %,
правый канал со связью, обход Advanced, Trim +12 дБ и Low Cut 200 Гц.
При 48 кГц штатный нормированный максимум Advanced изменился с 0,9995
до 0,9597 между 64 и 1024 отсчётами.

После 16-ui-gate передать выбранный движок и его ослабление одним снимком,
убрать условие Legacy Amount в редакторе. Подписать «Legacy Low GR» и
«Advanced Focus GR» в дБ. Остались U04–U06, U09, U14, сценарии 0/100 и
100/0 со сменой движка, транспорт, побитовое сравнение BuzzRig до и после,
окна AU/VST3 в REAPER. В сателлит и карточку владельца изменения не вносились.

## Интеграция в BuzzRig (25.12.2026)

Ветка `main`, база `8768bc8`. Статус: **partial** (осталась проверка окна AU/VST3 в REAPER).

- [ChugShaper.h](file:///Volumes/yattzy/ReaperProjects/Pitch/src/buzzrig/dsp/ChugShaper.h): добавлен `reductionDb(int channels) const noexcept` (ослабление по `min(state_[0..channels-1].lowGain)` в дБ, `< 0,005 дБ → 0`, без учёта Trim и постоянного ФВЧ; при обходе/неактивности `0`).
- [BuzzRigProcessor.h](file:///Volumes/yattzy/ReaperProjects/Pitch/src/buzzrig/BuzzRigProcessor.h), [BuzzRigProcessor.cpp](file:///Volumes/yattzy/ReaperProjects/Pitch/src/buzzrig/BuzzRigProcessor.cpp): единый атомарный снимок `ChugMeterSnapshot` (`uiChugMeter_`, `std::atomic<uint64_t>` — биты `float` + флаг движка) обновляется в `processChug()` без аллокаций и блокировок и сбрасывается в `reset()` и `releaseResources()`.
- [PreFxTab.h](file:///Volumes/yattzy/ReaperProjects/Pitch/src/buzzrig/ui/tabs/PreFxTab.h), [BuzzRigEditor.h](file:///Volumes/yattzy/ReaperProjects/Pitch/src/buzzrig/BuzzRigEditor.h), [BuzzRigEditor.cpp](file:///Volumes/yattzy/ReaperProjects/Pitch/src/buzzrig/BuzzRigEditor.cpp): добавлен `showMeter(reductionDb, advancedEngine)`. Убрана зависимость отображения Advanced от Legacy Amount: в Legacy подпись `LEGACY LOW GR: -X.X dB`, в Advanced — `ADV FOCUS GR: -X.X dB` и полоска уровня (не перекрывает `PDC` и кнопку обхода).
- [buzzrig_chug_shell_test.cpp](file:///Volumes/yattzy/ReaperProjects/Pitch/tests/buzzrig_chug_shell_test.cpp): добавлены проверки 0/100 и 100/0, Bypass, сброса транспорта и матрицы 44,1/48/96 кГц × 64/256/511/1024 против поотсчётного эталона (`maxErrDb = 0.000000`, `maxDecayLag = 0`).

### Проверки

- `buzzrig_chug_shell_test` (`build-orch-m3`): **PASS** (8,30 с).
- Побитовая идентичность `buzzrig_render` на `DI_A01.wav` (48 кГц / 512, до vs после):
  - `legacy_100`: `dfac4fee293b43c11449ed767c52063a791efd1137bb4a85bda19de9127f55f5` — **BIT-IDENTICAL**
  - `adv_100`: `234948c12bf47946d86e40a8ff2e790d9006ad85d4cb1b8c4060a90dfd1b8098` — **BIT-IDENTICAL**
- Не проверено: окно AU/VST3 в REAPER.
