#!/usr/bin/env python3
"""v3 11-mir-cpu: runs buzzrig_mir_bench in parts, one after another, and prints the summary.

  python3 docs/gojira-measurements/v3/iterations/11-mir-cpu.py --bench <build>/buzzrig_mir_bench

--trial      short cells, no idle-machine checks; numbers are NOT results.
--resume     keep the parts already accepted in --out-dir.
--summary    only rebuild the tables from the CSV files in --out-dir.
"""
import argparse, csv, itertools, os, statistics, subprocess, sys, time
from pathlib import Path

REPO = Path(__file__).resolve().parents[4]
sys.dont_write_bytecode = True
MAIN_DI = Path("/Volumes/yattzy/ReaperProjects/Pitch/docs/archive/v2/ab-verification/work/in/DI_A01.wav")
RATES, BLOCKS, CONVS, IRS = (48000, 96000), (64, 512), ("uniform", "nonuniform"), (21, 200, 500)
BUSY = {"ninja", "clang", "clang++", "cc1plus", "c++", "ld", "cmake", "ctest", "xcodebuild"}
TARGET = 70.0


def parts(combo_n="6"):
    """(name, mode, cells, assumed load for the time estimate, bench arguments)"""
    out = []
    # Since 11-mir-dsp the bench runs the real DualCabIR: six slots, uniform. CONVS and N = 8 stay for older results.
    for sr, block, conv in itertools.product(RATES, BLOCKS, ("uniform",)):
        load = (0.015 if sr == 48000 else 0.05) * (2 if block == 64 else 1)
        out.append((f"slots-{sr}-{block}-{conv}", "slots", 9, load,
                    ["--mode", "slots", "--sr", sr, "--block", block]))
    for sr, block in itertools.product(RATES, BLOCKS):
        out.append((f"chain-{sr}-{block}", "chain", 4, 0.2 if sr == 48000 else 0.45,
                    ["--mode", "chain", "--sr", sr, "--block", block, "--variant", "base,heavy,base-nocab,heavy-nocab"]))
    for sr, block, conv, ir in itertools.product(RATES, BLOCKS, ("uniform",), IRS):
        out.append((f"combo-{sr}-{block}-{conv}-{ir}", "combo", len(combo_n.split(",")), 0.15 if sr == 48000 else 0.3,
                    ["--mode", "combo", "--sr", sr, "--block", block, "--ir", ir,
                     "--n", combo_n, "--variant", "base"]))
    for sr, block in itertools.product(RATES, BLOCKS):
        out.append((f"paced-chain-{sr}-{block}", "paced", 2, 1.0,
                    ["--mode", "chain", "--sr", sr, "--block", block, "--variant", "base,heavy", "--paced"]))
        out.append((f"paced-slots-{sr}-{block}", "paced", 2, 1.0,
                    ["--mode", "slots", "--sr", sr, "--block", block, "--n", "6", "--ir", "500", "--paced"]))
    return out


def busy_processes():
    found = set()
    for line in subprocess.run(["ps", "-axo", "comm="], capture_output=True, text=True).stdout.splitlines():
        name = os.path.basename(line.strip())
        if name in BUSY or name.endswith("_test"):
            found.add(name)
    return sorted(found)


def run_part(cmd, watch):
    """Returns (exit code, names of build/test processes seen before, during or after)."""
    seen = set(busy_processes()) if watch else set()
    proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL)
    try:
        while True:
            try:
                proc.wait(timeout=3)
                break
            except subprocess.TimeoutExpired:
                if watch:
                    seen |= set(busy_processes())
    finally:
        if proc.poll() is None:
            proc.kill()
    if watch:
        seen |= set(busy_processes())
    return proc.returncode, sorted(seen)


def fmt_time(sec):
    return f"{sec / 60:.0f} мин" if sec >= 90 else f"{sec:.0f} с"


def measure(a, out):
    plan = [(r, p) for r in range(1, a.repeats + 1) for p in parts(a.combo_n)
            if not (a.no_paced and p[1] == "paced") and (not a.only or p[1] in a.only.split(","))]
    estimate = lambda p: p[2] * (0.5 + (a.seconds + a.warmup) * p[3])
    total = sum(estimate(p) for _, p in plan)
    print(f"Частей: {len(plan)}, ячеек: {sum(p[2] for _, p in plan)}, оценка: {fmt_time(total)}", flush=True)
    if not a.trial:
        busy, load = busy_processes(), os.getloadavg()[0]
        if busy or load > a.max_load:
            sys.exit(f"Отказ: load1={load:.2f} (предел {a.max_load}), процессы сборки/тестов: {busy or 'нет'}")
        if "REAPER" in subprocess.run(["ps", "-axo", "comm="], capture_output=True, text=True).stdout:
            print("ВНИМАНИЕ: запущен REAPER", flush=True)

    queue, attempts, done_est, start = list(plan), {}, 0.0, time.time()
    failed = []
    while queue:
        repeat, part = queue.pop(0)
        name, _, _, _, args = part
        final = out / f"r{repeat}-{name}.csv"
        if a.resume and final.exists():
            total -= estimate(part)
            continue
        tmp = out / f"r{repeat}-{name}.partial"
        tmp.unlink(missing_ok=True)
        load = os.getloadavg()[0]
        for _ in range(24):  # our own previous part keeps load1 up for a while
            if a.trial or load <= a.max_load + 1.5:
                break
            time.sleep(5)
            load = os.getloadavg()[0]
        cmd = [str(a.bench)] + [str(x) for x in args] + [
            "--seconds", str(a.seconds), "--warmup", str(a.warmup), "--repeat", str(repeat),
            "--nam", str(a.nam), "--di", str(a.di), "--out", str(tmp)]
        code, seen = run_part(cmd, not a.trial)
        if code != 0:
            sys.exit(f"Стенд завершился с кодом {code}: {' '.join(cmd)}")
        disturbed = not a.trial and (bool(seen) or load > a.max_load + 1.5)
        key = (repeat, name)
        attempts[key] = attempts.get(key, 0) + 1
        if disturbed:
            tmp.rename(out / f"r{repeat}-{name}.disturbed{attempts[key]}")
            print(f"  помеха в {name} (повтор {repeat}): load1={load:.2f}, процессы {seen}", flush=True)
            if attempts[key] < 3:
                queue.append((repeat, part))
            else:
                failed.append(f"r{repeat}-{name}")
            continue
        tmp.rename(final)
        done_est += estimate(part)
        eta = (time.time() - start) * max(total - done_est, 0) / done_est
        print(f"  готово r{repeat} {name}; прошло {fmt_time(time.time() - start)}, осталось ~{fmt_time(eta)}", flush=True)
    if failed:
        print("НЕ ИЗМЕРЕНЫ из-за помех (повторить с --resume):", ", ".join(failed))
    print(f"Замер занял {fmt_time(time.time() - start)}")


def summarise(a, out):
    rows = []
    for f in sorted(out.glob("r*.csv")):
        with f.open() as h:
            rows += list(csv.DictReader(h))
    if not rows:
        sys.exit(f"Нет CSV в {out}")
    keys = ("mode", "variant", "slots", "conv", "ir_ms", "sr", "block", "paced")
    cells = {}
    for r in rows:
        cells.setdefault(tuple(r[k] for k in keys), []).append(r)
    med = {}
    for k, rs in cells.items():
        m = {c: statistics.median(float(r[c]) for r in rs) for c in ("p50", "p95", "p99", "p995", "max")}
        m["n"] = len(rs)
        m["over"] = sum(int(r["over"]) for r in rs)
        for c in ("p50", "p99"):
            v = [float(r[c]) for r in rs]
            m["spread_" + c] = 100 * (max(v) - min(v)) / m[c] if m[c] > 0 else 0.0
        med[k] = m

    lines = []
    w = lines.append
    if a.trial or any(float(r["audio_s"]) < 20 for r in rows):
        w("**ПРОБНЫЙ ПРОГОН: это не результаты.**\n")
    loads = [float(r["load_before"]) for r in rows]
    w(f"CPU: {rows[0]['cpu']}; сборка: {', '.join(sorted({r['build'] for r in rows}))}; QoS: "
      f"{', '.join(sorted({r['qos'] for r in rows}))}; load1 перед ячейками {min(loads):.2f}…{max(loads):.2f} "
      f"(медиана {statistics.median(loads):.2f}), после {max(float(r['load_after']) for r in rows):.2f} максимум.")
    w(f"Выделений памяти в измеряемых колбэках: стенд слотов "
      f"{sum(int(r['allocs']) for r in rows if r['mode'] == 'slots')}, цепочка и combo "
      f"{sum(int(r['allocs']) for r in rows if r['mode'] != 'slots')}.")
    unstable = [k for k, m in med.items() if m["n"] > 1 and m["spread_p50"] > 10]
    w(f"Ячеек: {len(med)}; с разбросом медиан (max−min)/медиана > 10 %: {len(unstable)}.\n")

    w("## Ячейки (медиана по повторам, % длительности блока)\n")
    w("| режим | вариант | N | свёртка | IR мс | fs | блок | темп | n | p50 | p95 | p99 | max | >100 % | разброс p50/p99 % |")
    w("|" + "---|" * 15)
    order = lambda k: (k[7], k[0], k[1], int(k[5]), int(k[6]), k[3], int(k[2]), int(k[4]))
    for k in sorted(med, key=order):
        m = med[k]
        flag = " ⚠" if m["n"] > 1 and m["spread_p50"] > 10 else ""
        w(f"| {k[0]} | {k[1]} | {k[2]} | {k[3]} | {k[4]} | {k[5]} | {k[6]} | {'реальный' if k[7] == '1' else 'подряд'} "
          f"| {m['n']} | {m['p50']:.2f} | {m['p95']:.2f} | {m['p99']:.2f} | {m['max']:.2f} | {m['over']} "
          f"| {m['spread_p50']:.0f}/{m['spread_p99']:.0f}{flag} |")

    w(f"\n## Бюджет: вся цепочка с N слотами, p99 < {TARGET:.0f} %\n")
    w("Σ99 = p99 цепочки без Cab + p99 N слотов; граница = p99.5 + p99.5 (строгая верхняя граница p99 суммы без учёта "
      "взаимного влияния на кэш); прямой = p99 одного колбэка «цепочка без Cab + N слотов» (только base, по умолчанию N 6). "
      "Вердикт: прямой замер, если он есть, иначе Σ99.\n")
    w("| цепочка | fs | блок | свёртка | N | IR мс | Σ99 | граница | прямой | вердикт |")
    w("|" + "---|" * 10)
    passing = {}
    for variant, sr, block, conv, n, ir in itertools.product(("base", "heavy"), RATES, BLOCKS, CONVS, (2, 4, 6, 8), IRS):
        chain = med.get(("chain", variant + "-nocab", "0", "-", "0", str(sr), str(block), "0"))
        slots = med.get(("slots", "-", str(n), conv, str(ir), str(sr), str(block), "0"))
        direct = med.get(("combo", variant + "-nocab", str(n), conv, str(ir), str(sr), str(block), "0"))
        if not chain or not slots:
            continue
        s99, bound = chain["p99"] + slots["p99"], chain["p995"] + slots["p995"]
        value = direct["p99"] if direct else s99
        ok = value < TARGET
        passing.setdefault((variant, sr, block, conv), {}).setdefault(n, [])
        if ok:
            passing[(variant, sr, block, conv)][n].append(ir)
        direct_text = "%.1f" % direct["p99"] if direct else "—"
        w(f"| {variant} | {sr} | {block} | {conv} | {n} | {ir} | {s99:.1f} | {bound:.1f} "
          f"| {direct_text} | {'проходит' if ok else 'нет'} |")

    w("\n## Самая длинная проходящая IR, мс (— не проходит ни одна)\n")
    w("| цепочка | fs | блок | свёртка | p99 цепочки без Cab | N=2 | N=4 | N=6 | N=8 |")
    w("|" + "---|" * 9)
    for (variant, sr, block, conv), by_n in passing.items():
        cols = [str(max(by_n[n])) if by_n.get(n) else "—" for n in (2, 4, 6, 8)]
        base = med[("chain", variant + "-nocab", "0", "-", "0", str(sr), str(block), "0")]["p99"]
        w(f"| {variant} | {sr} | {block} | {conv} | {base:.1f} | " + " | ".join(cols) + " |")
    text = "\n".join(lines) + "\n"
    (out / "summary.md").write_text(text)
    print(text)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--bench", type=Path, default=REPO / "build-main/buzzrig_mir_bench")
    p.add_argument("--nam", type=Path,
                   default=REPO / "third_party/NeuralAmpModelerCore/example_models/wavenet_a1_standard.nam")
    p.add_argument("--di", type=Path, default=MAIN_DI)
    p.add_argument("--out-dir", type=Path)
    p.add_argument("--repeats", type=int, default=3)
    p.add_argument("--seconds", type=float)
    p.add_argument("--warmup", type=float)
    p.add_argument("--max-load", type=float, default=3.0)
    p.add_argument("--only", help="slots,chain,combo,paced")
    p.add_argument("--combo-n", default="6", help="slot counts of the direct chain + slots cells")
    p.add_argument("--no-paced", action="store_true")
    p.add_argument("--trial", action="store_true")
    p.add_argument("--resume", action="store_true")
    p.add_argument("--summary", action="store_true")
    a = p.parse_args()
    if a.seconds is None:
        a.seconds = 1.0 if a.trial else 20.0
    if a.warmup is None:
        a.warmup = 0.2 if a.trial else 2.0
    if a.trial:
        a.repeats = min(a.repeats, 2)
    elif a.seconds < 20 and not a.summary:
        sys.exit("Отказ: замер требует --seconds >= 20 (для пробы есть --trial)")
    out = a.out_dir or Path(__file__).with_name("11-mir-cpu-trial" if a.trial else "11-mir-cpu-results")
    out.mkdir(parents=True, exist_ok=True)
    if not a.summary:
        for f in (a.bench, a.nam, a.di):
            if not f.is_file():
                sys.exit(f"Нет файла: {f}")
        if not a.resume and any(out.glob("r*.csv")):
            sys.exit(f"В {out} уже есть части замера: --resume или другой --out-dir")
        measure(a, out)
    summarise(a, out)


if __name__ == "__main__":
    main()
