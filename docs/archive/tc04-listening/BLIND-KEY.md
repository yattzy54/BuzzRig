# TC-04 · Слепое A/B-прослушивание (Gojira X vs Live vs HQ f=0.70 vs HQ f=0.35)

Фрагменты выровнены по целевому уровню **−24,00 dBFS** active RMS (окна 50 мс выше −50 dBFS; внутри каждого набора разброс между A/B/C/D ≤ 0,09 дБ, в `set01` итоговый active RMS ≈ −26,16 dBFS после включения тихих кадров > −50 dBFS), пик ограничен **≤ −3,1 dBFS**, формат 48 кГц / 24-бит моно PCM, фейд 10 мс на краях.
Детерминированная перемешка (`random.Random(20261204)`). **Не открывать до завершения слепого прослушивания.**

| Набор | Кейс | Интервал | Окно, с | A | B | C | D |
|---|---|---:|---|---|---|---|---|
| `set01_chords_m12` | `tr_m12_A05` | `-12` | `19.00–27.00` | BuzzRig HQ before (f=0.70) | BuzzRig Live | Gojira X | BuzzRig HQ after (f=0.35) |
| `set02_tremolo_m12` | `tr_m12_A03` | `-12` | `41.50–49.50` | BuzzRig Live | BuzzRig HQ before (f=0.70) | BuzzRig HQ after (f=0.35) | Gojira X |
| `set03_tremolo_m05` | `tr_m05_A03` | `-5` | `41.50–49.50` | BuzzRig Live | BuzzRig HQ after (f=0.35) | BuzzRig HQ before (f=0.70) | Gojira X |
| `set04_palmmute_m12` | `tr_m12_A04` | `-12` | `20.00–28.00` | BuzzRig HQ after (f=0.35) | BuzzRig Live | Gojira X | BuzzRig HQ before (f=0.70) |
| `set05_palmmute_p07` | `tr_p07_A04` | `+7` | `20.00–28.00` | BuzzRig HQ before (f=0.70) | BuzzRig HQ after (f=0.35) | BuzzRig Live | Gojira X |

## Проверка громкости и пиков

| Файл | Метка | Active RMS, dBFS | Peak, dBFS |
|---|---|---:|---:|
| `set01_chords_m12_A.wav` | BuzzRig HQ before (f=0.70) | -26.14 | -7.85 |
| `set01_chords_m12_B.wav` | BuzzRig Live | -26.16 | -8.31 |
| `set01_chords_m12_C.wav` | Gojira X | -26.18 | -8.27 |
| `set01_chords_m12_D.wav` | BuzzRig HQ after (f=0.35) | -26.14 | -7.47 |
| `set02_tremolo_m12_A.wav` | BuzzRig Live | -24.00 | -7.89 |
| `set02_tremolo_m12_B.wav` | BuzzRig HQ before (f=0.70) | -24.01 | -8.73 |
| `set02_tremolo_m12_C.wav` | BuzzRig HQ after (f=0.35) | -24.00 | -9.70 |
| `set02_tremolo_m12_D.wav` | Gojira X | -24.01 | -8.70 |
| `set03_tremolo_m05_A.wav` | BuzzRig Live | -24.01 | -7.63 |
| `set03_tremolo_m05_B.wav` | BuzzRig HQ after (f=0.35) | -24.01 | -9.52 |
| `set03_tremolo_m05_C.wav` | BuzzRig HQ before (f=0.70) | -24.01 | -8.75 |
| `set03_tremolo_m05_D.wav` | Gojira X | -24.01 | -8.40 |
| `set04_palmmute_m12_A.wav` | BuzzRig HQ after (f=0.35) | -24.37 | -4.23 |
| `set04_palmmute_m12_B.wav` | BuzzRig Live | -24.34 | -5.68 |
| `set04_palmmute_m12_C.wav` | Gojira X | -24.43 | -5.34 |
| `set04_palmmute_m12_D.wav` | BuzzRig HQ before (f=0.70) | -24.37 | -3.12 |
| `set05_palmmute_p07_A.wav` | BuzzRig HQ before (f=0.70) | -24.37 | -5.53 |
| `set05_palmmute_p07_B.wav` | BuzzRig HQ after (f=0.35) | -24.34 | -5.25 |
| `set05_palmmute_p07_C.wav` | BuzzRig Live | -24.34 | -4.92 |
| `set05_palmmute_p07_D.wav` | Gojira X | -24.37 | -5.21 |
