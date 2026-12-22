#!/usr/bin/env python3
"""Monitoring for BuzzRig v3 tasks: statuses in BOARD.md, descriptions in TASKS.md.

  board.py                    summary
  board.py release [NAME]     open waves for MVP | 1.0 | 1.5 | 2.0 | Резерв
  board.py show ID            card and board row
  board.py set ID STATUS      done | partial | progress | next | todo | blocked
  board.py sync               regenerate the overview block and stage counters
  board.py check              verify BOARD.md, TASKS.md cards and the wave table agree (exit 1 on errors)
"""
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
BOARD = HERE / "BOARD.md"
TASKS = HERE / "TASKS.md"
BEGIN = "<!-- overview:begin (board.py sync, не править вручную) -->"
END = "<!-- overview:end -->"
STATUS = {"done": "✅", "partial": "🟡", "progress": "🔄", "next": "➡️", "todo": "⬜", "blocked": "⛔"}
NAME = {v: k for k, v in STATUS.items()}
ROW = re.compile(r"^(\s*- )(✅|🟡|🔄|➡️|⬜|⛔) `([0-9a-z-]+)`(.*)$")
SUMMARY = re.compile(r"^<summary><b>(.+?)</b>.*</summary>$")


def read_rows(lines):
    """id -> (line number, icon, text, stage title)"""
    rows, stage, errors = {}, "", []
    for n, line in enumerate(lines):
        if m := SUMMARY.match(line):
            stage = m.group(1)
        elif m := ROW.match(line):
            ident = m.group(3)
            if ident in rows:
                errors.append(f"дубль строки на доске: {ident}")
            rows[ident] = (n, m.group(2), m.group(4).lstrip(" —·"), stage)
    return rows, errors


def read_cards(text):
    """full cards: id -> {title, body, who, deps}; table: set of ids"""
    cards, table = {}, set()
    for block in re.split(r"(?m)^(?=#{2,3} |---$)", text):
        m = re.match(r"### ([0-9a-z-]+) · (.+)", block)
        if not m:
            table.update(re.findall(r"(?m)^\| `([0-9a-z-]+)` \|", block))
            continue
        who = re.search(r"(?m)^- Исполнитель: (.+)$", block)
        deps = re.search(r"(?m)^- Зависит: (.+)$", block)
        dep_text = deps.group(1).strip() if deps else "—"
        cards[m.group(1)] = {
            "title": m.group(2).strip(),
            "body": block.strip(),
            "fields": set(re.findall(r"(?m)^- ([А-Яа-яЁё ]+?)(?: \d+)?:", block)),
            "who": who.group(1).strip() if who else "",
            "deps": [] if dep_text == "—" else [d.strip() for d in dep_text.split(",")],
        }
    return cards, table


def waiting(card, rows):
    """unmet dependencies of a card"""
    out = []
    for dep in card["deps"]:
        ident = dep.rstrip("!")
        accepted = {"✅"} if dep.endswith("!") else {"✅", "🟡"}
        if ident not in rows or rows[ident][1] not in accepted:
            out.append(dep)
    return out


RELEASES = ("MVP", "1.0", "1.5", "2.0", "Резерв")


def waves(text):
    """Read the two work columns in document order. Gate prose is not a task."""
    plan = re.search(r"(?ms)^## План работ$(.*?)^## ", text)
    for line in plan.group(1).splitlines() if plan else ():
        if not line.startswith("|"):
            continue
        cells = line.split("|")
        release, _, wave = cells[1].strip().partition(" ")
        for lane, cell in zip(("основная", "рядом"), cells[2:4]):
            for ident in re.findall(r"`([0-9a-z-]+)`", cell):
                yield ident, release, wave, lane


def release_view(rows, cards, selected=None):
    """Open work only. Retained partial rows can still carry a wave."""
    plan = list(waves(TASKS.read_text(encoding="utf-8")))
    assigned = {item[0] for item in plan}
    if selected is None:
        print("Открытые задачи по волнам · DONE исключены")
    for title in RELEASES:
        if selected and selected.casefold() != title.casefold():
            continue
        items = [(i, w, lane) for i, r, w, lane in plan
                 if r == title and i in rows and rows[i][1] != "✅"]
        counts = " ".join(f"{icon} {sum(rows[i][1] == icon for i, _, _ in items)}"
                          for icon in STATUS.values() if icon != "✅")
        print(f"{title} · {len(items)} · {counts}")
        if not selected:
            continue
        previous = None
        for i, wave, lane in items:
            if wave != previous:
                print(f"\n{wave}")
                previous = wave
            card = cards.get(i)
            icon = rows[i][1]
            if icon in ("🔄", "⛔") or not card:
                reason = "см. show " + i
            else:
                deps = waiting(card, rows)
                reason = card["who"]
                if deps:
                    reason += " ждёт " + ", ".join(deps)
            print(f"  {icon} {i} [{lane}, {reason}] {card['title'] if card else rows[i][2]}")
    if selected and selected.casefold() not in {r.casefold() for r in RELEASES}:
        sys.exit("Выберите " + ", ".join(RELEASES))
    residual = [i for i, row in rows.items() if i not in assigned and row[1] != "✅"]
    print(f"Вне волн по всей доске · {len(residual)}. Остатки см. в конце TASKS.md и через show ID.")


def groups(rows, cards, order):
    progress = [i for i, r in rows.items() if r[1] == "🔄"]
    ready, human, later = [], [], []
    for ident, card in cards.items():
        if ident not in rows or rows[ident][1] not in ("➡️", "⬜", "🟡"):
            continue
        # a PARTIAL row with a full card still has agent or human work described there
        if card["who"] == "человек":
            human.append(ident)
        elif waiting(card, rows) or "после решения" in card["who"]:
            later.append(ident)
        else:
            ready.append(ident)
    ready.sort(key=lambda i: (rows[i][1] != "➡️", order.get(i, len(order))))
    blocked = [i for i, r in rows.items() if r[1] == "⛔"]
    return progress, ready, human, later, blocked


def overview(rows, cards):
    plan = list(waves(TASKS.read_text(encoding="utf-8")))
    order = {item[0]: n for n, item in enumerate(plan)}
    labels = {i: f"{r} {wave.split()[0]}" for i, r, wave, _ in plan if wave}
    progress, ready, human, later, blocked = groups(rows, cards, order)
    count = {icon: sum(r[1] == icon for r in rows.values()) for icon in STATUS.values()}
    out = [BEGIN, "",
           f"**Всего {len(rows)}** · ✅ {count['✅']} · 🟡 {count['🟡']} · 🔄 {count['🔄']}"
           f" · ➡️ {count['➡️']} · ⬜ {count['⬜']} · ⛔ {count['⛔']}", ""]

    def table(title, ids, extra=None):
        out.extend([f"## {title} ({len(ids)})", ""])
        if not ids:
            out.extend(["Пусто.", ""])
            return
        out.extend(["| ID | Волна | Задача |" + (" Ждёт |" if extra else ""),
                    "|---|---|---|" + ("---|" if extra else "")])
        for i in ids:
            title_text = cards[i]["title"] if i in cards else rows[i][2]
            row = f"| {rows[i][1]} [`{i}`](TASKS.md) | {labels.get(i, "—")} | {title_text} |"
            out.append(row + (f" {extra(i)} |" if extra else ""))
        out.append("")

    def reason(i):
        if i not in cards:
            return "см. строку доски"
        deps = ", ".join(waiting(cards[i], rows))
        return deps or cards[i]["who"].replace("агент ", "")

    table("Сейчас в работе", progress)
    reserve = {i for i, r, _, _ in plan if r == "Резерв"}
    table("Можно брать по порядку волн", [i for i in ready if i not in reserve])
    if any(i in reserve for i in ready):
        table("Резерв по запросу", [i for i in ready if i in reserve])
    table("Нужен человек", human, lambda i: ", ".join(waiting(cards[i], rows)) or "можно сейчас")
    table("Ждут зависимости или решения", later, reason)
    if blocked:
        table("Заблокированы", blocked)
    out.append(END)
    return out


def render(lines):
    """BOARD.md lines with fresh overview and stage counters"""
    rows, _ = read_rows(lines)
    cards, _ = read_cards(TASKS.read_text(encoding="utf-8"))
    out = list(lines)
    for n, line in enumerate(out):
        if m := SUMMARY.match(line):
            stage = [r[1] for r in rows.values() if r[3] == m.group(1)]
            done, part = stage.count("✅"), stage.count("🟡")
            tail = f", {part} частично" if part else ""
            out[n] = f"<summary><b>{m.group(1)}</b> — {done}/{len(stage)} готово{tail}</summary>"
    a, b = out.index(BEGIN), out.index(END)
    out[a:b + 1] = overview(rows, cards)
    return out


def check(lines):
    rows, errors = read_rows(lines)
    cards, table = read_cards(TASKS.read_text(encoding="utf-8"))
    for ident, r in rows.items():
        if r[1] != "✅" and ident not in cards and ident not in table:
            errors.append(f"нет описания в TASKS.md: {ident}")
    for ident in sorted(set(cards) | table):
        if ident not in rows:
            errors.append(f"карточка без строки на доске: {ident}")
        elif rows[ident][1] == "✅":
            errors.append(f"готовая задача ещё описана в TASKS.md, убери: {ident}")
    for ident, card in cards.items():
        need = ["Исполнитель", "Зависит", "Сделать", "Приёмка"]
        if card["who"] != "человек":
            need += ["Файлы", "Проверка"]
        for field in need:
            if field not in card["fields"]:
                errors.append(f"нет поля «{field}»: {ident}")
        for dep in card["deps"]:
            if dep.rstrip("!") not in rows:
                errors.append(f"{ident}: неизвестная зависимость {dep}")
    plan = list(waves(TASKS.read_text(encoding="utf-8")))
    planned = [i for i, _, _, _ in plan]
    rank = {}
    for i, release, wave, _ in plan:
        if release not in RELEASES or not wave:
            errors.append(f"{i}: неизвестный релиз или пустая волна {release} {wave}")
        else:
            rank[i] = RELEASES.index(release)
    for i, card in cards.items():
        for dep in card["deps"]:
            if rank.get(dep.rstrip("!"), -1) > rank.get(i, len(RELEASES)):
                errors.append(f"{i}: зависимость из более позднего релиза {dep}")
    for ident in cards:
        if planned.count(ident) != 1:
            errors.append(f"в таблице волн должна быть ровно один раз: {ident} (сейчас {planned.count(ident)})")
    for ident in sorted(set(planned) - set(cards)):
        if ident in table and ident in rows and rows[ident][1] == "🟡" and planned.count(ident) == 1:
            continue
        errors.append(f"в таблице волн нет открытой карточки: {ident}")
    if not errors and render(lines) != lines:
        errors.append("обзор на доске устарел: выполни board.py sync")
    return errors


def main(argv):
    lines = BOARD.read_text(encoding="utf-8").split("\n")
    rows, _ = read_rows(lines)
    cards, _ = read_cards(TASKS.read_text(encoding="utf-8"))
    cmd = argv[0] if argv else "summary"

    if cmd == "summary":
        for line in overview(rows, cards):
            if not line.startswith("<!--"):
                print(re.sub(r"\[`(.+?)`\]\(TASKS\.md\)", r"\1", line).replace("**", ""))
    elif cmd == "release" and len(argv) in (1, 2):
        release_view(rows, cards, argv[1] if len(argv) == 2 else None)
    elif cmd == "show" and len(argv) == 2:
        ident = argv[1]
        if ident not in rows:
            sys.exit(f"нет такой задачи: {ident}")
        print(f"{rows[ident][1]} {NAME[rows[ident][1]].upper()} · {rows[ident][3]}\n{rows[ident][2]}\n")
        for i, release, wave, lane in waves(TASKS.read_text(encoding="utf-8")):
            if i == ident:
                print(f"{release} · {wave} · {lane}\n")
        if ident in cards:
            print(cards[ident]["body"])
        else:
            for line in TASKS.read_text(encoding="utf-8").split("\n"):
                if line.startswith(f"| `{ident}` |"):
                    print(line)
    elif cmd == "set" and len(argv) == 3 and argv[2] in STATUS:
        ident = argv[1]
        if ident not in rows:
            sys.exit(f"нет такой задачи: {ident}")
        n = rows[ident][0]
        m = ROW.match(lines[n])
        lines[n] = f"{m.group(1)}{STATUS[argv[2]]} `{ident}`{m.group(4)}"
        BOARD.write_text("\n".join(render(lines)), encoding="utf-8")
        print(f"{ident}: {argv[2]}")
        if argv[2] == "done":
            print("Убери карточку и ID в таблице волн из TASKS.md, затем выполни check.")
    elif cmd == "sync":
        BOARD.write_text("\n".join(render(lines)), encoding="utf-8")
    elif cmd == "check":
        errors = check(lines)
        print("\n".join(errors) if errors else f"OK: {len(rows)} задач, расхождений нет")
        sys.exit(1 if errors else 0)
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
