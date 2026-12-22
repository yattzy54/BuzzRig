#!/usr/bin/env python3
"""09-live, конец ноты tr_m12_A02. Запуск с путём к buzzrig_render и необязательным путём к DI."""
import argparse
import hashlib
import math
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[4] / "archive/regression"))
import regress as reg

DI_SHA = "93855dbde7b7b4f95edcf2971574ca5b2ee079d4a6a658f23b22aad6dc98205b"
# Принятые уровни v11 из 09-live.md, дБFS. Двусторонний допуск 1 дБ
# отсекает и возврат эха v10 (+6,9…10,5 дБ), и выпадение полезного сигнала.
WINDOWS = [(12400, 12440, -38.5), (12420, 12460, -52.2), (12440, 12500, -62.8)]
HOP = 48  # отсчётов в мс при 48 кГц


def check(samples, label):
    levels = []
    for start, end, _ in WINDOWS:
        part = samples[start * HOP:end * HOP]
        power = sum(v * v for v in part) / len(part)
        levels.append(10 * math.log10(max(power, 1e-12)))
    # Как в regress.di_compare. Для 12,400 с корреляция 0,582, поэтому берём
    # медиану задержки базы Live (1,991 мс ≈ 2 мс) после компенсации PDC.
    filtered = reg._hpf(samples[:], reg.DI_HF_HZ)
    width = reg.DI_HF_WIN
    rms = reg._env(filtered, width, HOP, -width // 2, len(samples) // HOP)
    peaks = reg.reattacks([round(20 * math.log10(max(v, 1e-6)), 3) for v in rms], 12400 + 2)
    # В эталоне tr_m12_A02 есть пик +9 мс (09-live.md), в DI пиков нет.
    extra = [p for p in peaks if abs(p - 9) > 3]
    print(label, "dBFS", *(f"{v:.2f}" for v in levels), "HF peaks (ms)", peaks, "extra", extra)
    return all(abs(v - base) <= 1 for v, (_, _, base) in zip(levels, WINDOWS)), extra


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("renderer", type=Path)
    parser.add_argument("di", type=Path, nargs="?")
    args = parser.parse_args()
    di = args.di or Path(next(r["input"] for r in reg.load_plan() if r["case"] == "tr_m12_A02"))
    if not di.is_file():
        raise SystemExit("НЕ ПРОВЕРЕНО. Передайте путь к DI A02 вторым аргументом")
    if hashlib.sha256(di.read_bytes()).hexdigest() != DI_SHA:
        raise SystemExit("НЕ ПРОВЕРЕНО. SHA-256 DI A02 отличается от 09-live.md")
    print("renderer SHA-256", hashlib.sha256(args.renderer.read_bytes()).hexdigest())
    with tempfile.TemporaryDirectory() as work:
        source = reg.to_float_wav(di, Path(work) / "in.wav")
        for block in (64, 512):
            out = Path(work) / f"out-{block}.wav"
            subprocess.run([args.renderer.resolve(), "--in", source, "--out", out,
                            "--all-off", "--block", str(block), "--compensate-latency",
                            "--set", "transpose=-12", "--set", "pitchHq=0", "--set", "chug=0",
                            "--quiet"], check=True)
            x = reg.decode_first(out)[:12600 * HOP]
            if len(x) < 12600 * HOP or not all(map(math.isfinite, x)):
                raise SystemExit(f"FAIL {block}, неверная длина или NaN/Inf")
            good, peaks = check(x, f"{block} Live")
            if not good or peaks:
                raise SystemExit(f"FAIL {block}, изменился хвост ноты")
            # Контроль чувствительности. Повтор последних 20 мс с задержкой 40 мс и уровнем −6 дБ.
            for i in range(12420 * HOP, 12440 * HOP):
                x[i] += 0.5 * x[i - 40 * HOP]
            good, peaks = check(x, f"{block} +echo")
            if good or not peaks:
                raise SystemExit(f"FAIL {block}, контрольный повтор пропущен")
    print("PASS tr_m12_A02")


if __name__ == "__main__":
    main()
