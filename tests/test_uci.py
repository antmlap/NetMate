"""Check live UCI control and the tactics harness without external engines."""

import re
import subprocess
import threading
import unittest

from bench_tactics import ENGINE, ROOT, scored_move


class TacticsTest(unittest.TestCase):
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


class UciTest(unittest.TestCase):
    def setUp(self):
        self.engine = subprocess.Popen(
            [str(ENGINE)], cwd=ROOT, text=True, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
        )
        # A blocked command must fail the test instead of hanging the suite.
        self.watchdog = threading.Timer(5, self.engine.kill)
        self.watchdog.start()

    def tearDown(self):
        try:
            if self.engine.poll() is None:
                self.send("quit")
                self.assertEqual(self.engine.wait(), 0)
        finally:
            self.watchdog.cancel()
            self.engine.stdin.close()
            self.engine.stdout.close()

    def send(self, command):
        self.engine.stdin.write(command + "\n")
        self.engine.stdin.flush()

    def read_until(self, prefix):
        lines = []
        for line in self.engine.stdout:
            lines.append(line)
            if line.startswith(prefix):
                return "".join(lines)
        self.fail(f"Engine exited or timed out before {prefix!r}, got {lines!r}")

    def test_book_can_be_disabled_and_restored(self):
        self.send("uci")
        self.assertIn("option name OwnBook type check default true", self.read_until("uciok"))
        for setting, depth in [(None, "0"), ("false", "1"), ("true", "0")]:
            if setting:
                self.send(f"setoption name OwnBook value {setting}")
            self.send("ucinewgame")
            self.send("position startpos")
            self.send("go depth 1")
            output = self.read_until("bestmove ")
            self.assertEqual(re.findall(r"^info depth (\d+)", output, re.MULTILINE), [depth])

    def test_changing_shared_options_stops_the_previous_search(self):
        self.send("position startpos moves a2a3")
        self.send("go infinite")
        self.read_until("info depth 1 ")
        self.send("setoption name Hash value 4")
        self.send("isready")
        self.assertEqual(self.read_until("readyok").count("bestmove "), 1)
        self.send("go depth 1")
        self.assertIn("info depth 1 ", self.read_until("bestmove "))

    def test_ready_while_searching_then_stop(self):
        self.send("position startpos moves a2a3")
        self.send("go infinite")
        self.read_until("info depth 1 ")
        self.send("isready")
        progress = self.read_until("readyok")
        self.assertNotIn("bestmove", progress)
        self.assertTrue(progress.endswith("readyok\n"))
        # Readiness must neither wait for nor cancel the active search.
        self.assertNotIn("bestmove", self.read_until("info depth "))
        self.send("stop")
        self.assertRegex(self.read_until("bestmove "), r"(?m)^bestmove [a-h][1-8][a-h][1-8]$")
        self.send("isready")
        self.assertEqual(self.read_until("readyok"), "readyok\n")


if __name__ == "__main__":
    unittest.main()
