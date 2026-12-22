"""Run with python3 -B test_board.py. All writes go to a private fixture."""
import io
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from unittest.mock import patch

import board


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        paths = patch.multiple(board, TASKS=Path(tmp.name)/"TASKS.md", BOARD=Path(tmp.name)/"BOARD.md")
        paths.start()
        self.addCleanup(paths.stop)
        board.BOARD.write_text(f"{board.BEGIN}\n{board.END}\n- ⬜ `a` — A\n- ⬜ `b` — B\n")
        board.TASKS.write_text("""## План работ
| MVP M1 | `a` | — | см. `b` |
| 1.0 R1 | — | `b` | — |
## Карточки
### a · A
- Исполнитель: человек
- Зависит: —
- Сделать: A
- Приёмка: A
### b · B
- Исполнитель: человек
- Зависит: a!
- Сделать: B
- Приёмка: B
""")
        self.cli("sync")

    def cli(self, *args):
        buf = io.StringIO()
        with redirect_stdout(buf):
            board.main(args)
        return buf.getvalue()

    def errors(self):
        return board.check(board.BOARD.read_text().split("\n"))

    def test_filter_and_status(self):
        self.assertEqual(self.errors(), [])
        self.cli("set", "a", "progress")
        view = self.cli("release", "mvp")
        self.assertIn("🔄 a", view)
        self.assertNotIn("⬜ b", view)
        self.assertIn("1.0 · R1 · рядом", self.cli("show", "b"))
        with self.assertRaises(SystemExit):
            self.cli("release", "3.0")

    def test_partial_and_done(self):
        self.cli("set", "a", "partial")
        text = board.TASKS.read_text()
        text = text[:text.index("### a")] + "| `a` | слух | отчёт |\n" + text[text.index("### b"):]
        board.TASKS.write_text(text)
        self.cli("sync")
        self.assertEqual(self.errors(), [])
        self.assertIn("ждёт a!", self.cli("release", "1.0"))
        self.cli("set", "a", "done")
        board.TASKS.write_text(text.replace("`a`", "—"))
        self.cli("sync")
        self.assertEqual(self.errors(), [])
        self.assertNotIn("ждёт", self.cli("release", "1.0"))
        self.assertIn("MVP · 0", self.cli("release"))

    def test_bad_release_duplicate_and_future_dependency(self):
        text = board.TASKS.read_text()
        for old, new, expected in [("MVP", "3.0", "неизвестный релиз"),
                                   ("`a`", "`a`, `a`", "ровно один раз"),
                                   ("Зависит: —", "Зависит: b", "более позднего релиза")]:
            board.TASKS.write_text(text.replace(old, new))
            self.assertIn(expected, str(self.errors()))


if __name__ == "__main__":
    unittest.main()
