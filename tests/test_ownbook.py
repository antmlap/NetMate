"""Ensure a benchmark can require search without disabling the book in normal play."""

import re
import subprocess
import unittest

from bench_tactics import ENGINE, ROOT, scored_move


class OwnBookTest(unittest.TestCase):
    def test_search_cannot_get_credit_for_a_book_or_fallback_move(self):
        evaluation = "info string eval cp 12 stm cp 12 nnue\n"
        move = "bestmove e2e4\n"
        book = evaluation + "info depth 0 score cp 15 pv e2e4\n" + move
        with self.assertRaisesRegex(RuntimeError, "Unexpected book"):
            scored_move(book, with_book=False)
        self.assertEqual(scored_move(book, with_book=True), "e2e4")
        self.assertEqual(scored_move(evaluation + move, with_book=False), "(timeout)")
        self.assertEqual(scored_move(book.replace("depth 0", "depth 1"), with_book=False), "e2e4")

    def test_missing_weights_fail_the_benchmark(self):
        with self.assertRaisesRegex(RuntimeError, "NNUE weights"):
            scored_move("info string eval cp 12 stm cp 12 hce\nbestmove e2e4\n", with_book=False)

    def test_book_can_be_disabled_and_restored(self):
        commands = ["uci"]
        for setting in (None, "false", "true"):
            if setting:
                commands.append(f"setoption name OwnBook value {setting}")
            commands.extend(["ucinewgame", "position startpos", "go depth 1", "isready"])

        run = subprocess.run(
            [str(ENGINE)], input="\n".join(commands) + "\n", cwd=ROOT,
            text=True, capture_output=True, check=True, timeout=5,
        )
        self.assertIn("option name OwnBook type check default true", run.stdout)
        self.assertEqual(re.findall(r"^info depth (\d+)", run.stdout, re.MULTILINE), ["0", "1", "0"])
        self.assertEqual(run.stdout.count("bestmove "), 3)


if __name__ == "__main__":
    unittest.main()
