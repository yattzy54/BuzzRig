# 09-pdc · Согласовать PDC BuzzRig и сателлита с аудиотрактом

База: `16205e2` (`main`). Сборка: `build-orch-m3` (Ninja, Release).

## Что сделано

1. `src/buzzrig/BuzzRigProcessor.{h,cpp}`:
   - Разделены составляющие задержки: `chainWithoutTranspose_` (WOW + OCT + `kDriveLatency` + ресемплеры NAM)
     и `transposeLat` (по фактическому `heardHq`).
   - В `updateReportedLatencyLocked()` убран таймаут `lastBlockMs_ < 1000u`: после первого блока с
     момента `prepareToPlay` / `releaseResources` (`transposeHeard_ >= 0`) и внутреннее выравнивание,
     и публикуемый хосту PDC строго следуют фактически звучащей ветке (`transposeHeard_`).
   - В `processBlock()` `blockChainLatency` вычисляется напрямую из `heardHq` и `chainWithoutTranspose_`,
     поэтому `mainLatency = tremLatency - transposeLatency` для `SUB`/`AIR` и `liveTotal` не расходятся с
     `transposeLatency` даже при паузе или офлайн-рендере без `performHousekeeping()`.
   - Добавлен `std::mutex latencyMutex_`, сериализующий `prepareToPlay()`, `releaseResources()` и
     `updateReportedLatency()`. Из `processBlock()` мьютекс **не захватывается**.
2. `src/satellite/TransposeSatelliteProcessor.h`:
   - Убран таймаут `lastBlockMs_ < 1000u` в `updateReportedLatencyLocked()`.
   - Добавлен `std::mutex latencyMutex_` для сериализации `prepareToPlay()`, `releaseResources()` и
     `updateReportedLatency()` (из `processBlock()` / `run()` не захватывается).
3. `tests/buzzrig_transpose_switch_test.cpp`:
   - Добавлены регрессионные проверки паузы `1.55 с` в середине перехода (BZ и SAT: PDC остаётся
     на слышимой ветке Live), отмены переключения во время прогрева и конкурентного чтения задержки
     во время повторного `prepareToPlay` `48 ↔ 96 кГц`.

## Проверки (`build-orch-m3`, CTest)

- `buzzrig_sub_connect_test`: **PASS** (12.75 с)
- `buzzrig_transpose_switch_test`: **PASS** (24.20 с, включая новые проверки паузы 1.55 с, отката и гонки `48/96`, 0 аллокаций в `processBlock`)
- `buzzrig_transpose_parity_test`: **PASS** (38.76 с)

## Не проверено

- Живой REAPER AU/VST3 и экспорт, прослушивание, а также прогон под TSan (прогоним в общей проверке перед установкой при необходимости).
