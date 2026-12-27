#!/usr/bin/env python3
"""Run NetMate against a curated tactical suite; score best-move hits at fixed time."""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ENGINE = ROOT / "netmate"

# (fen, accepted_uci_moves, id)
# Include both tactical wins and positions with multiple reasonable moves.
SUITE = [
    ("6k1/5ppp/8/8/8/8/5PPP/4R1K1 w - - 0 1", ["e1e8"], "Mate1a"),
    ("r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4", ["h5f7"], "Scholars"),
    ("5k2/8/5K2/8/8/8/8/7R w - - 0 1", ["h1h8"], "KRMate"),
    ("6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1", ["d1d8"], "BackRank"),
    ("4r1k1/ppp2ppp/8/3P4/8/8/PPP2PPP/4R1K1 w - - 0 1", ["e1e8"], "SimpleRx"),
    ("6k1/pp3ppp/8/2Pp4/3P4/8/PP3PPP/4R1K1 w - - 0 1", ["e1e8"], "MateClear"),
    ("8/8/8/8/8/5K2/4Q3/6k1 w - - 0 1", ["e2g2"], "MateCorner"),
    ("6k1/5ppp/8/8/8/8/5PPP/4Q1K1 w - - 0 1", ["e1e8"], "Qh8mate"),
    ("6k1/5ppp/8/2B5/8/5Q2/5PPP/6K1 w - - 0 1", ["f3a8", "f3f7"], "Qxf7mate"),
    ("4q1k1/5ppp/8/8/8/8/5PPP/4R1K1 w - - 0 1", ["e1e8"], "SacMate"),
    ("r3k2r/ppp2ppp/2n5/3qp3/2B5/2N5/PPP2PPP/R2QK2R w KQkq - 0 1", ["c4d5", "c3d5", "d1d5"], "HangQueen"),
    ("r2qkb1r/pp2nppp/3p4/2pNN1B1/2BnP3/3P4/PPP2PPP/R2QK2R w KQkq - 0 1", ["d5f6"], "FamousNf6"),
    # Legal's mate motif — Bxf7+
    ("r2qkbnr/ppp2ppp/2np4/4N3/2B1P1b1/2N5/PPPP1PPP/R1BQK2R w KQkq - 0 1", ["c4f7"], "GreekGift"),
    ("6k1/5ppp/8/8/8/8/1Q3PPP/6K1 w - - 0 1", ["b2b8"], "Qsac"),
    ("r2q1rk1/ppp2ppp/2n1bn2/3pp1B1/2B1P3/2NP1N2/PPP2PPP/R2QK2R w KQ - 0 1",
     ["g5f6", "c4d5", "e4d5", "c3d5"], "PinExploit"),
    ("6k1/5ppp/8/8/8/8/P1P2PPP/1Q4K1 w - - 0 1", ["b1b8"], "Qxc6"),
    ("r1bq2rk/pp3pbp/2n1p1p1/2p3N1/2B1P3/2P5/PP3PPP/R1BQ1RK1 w - - 0 1", ["g5f7"], "Nxf7"),
    ("7k/6pp/8/8/8/8/6PP/4R2K w - - 0 1", ["e1e8"], "MateOrHeavy"),
    ("rnbqkbnr/ppp2ppp/8/3pp3/4P3/5N2/PPPP1PPP/RNBQKB1R w KQkq - 0 3", ["e4d5", "f3e5"], "CenterTake"),
    ("r1bqk2r/pppp1ppp/2n2n2/2b1p3/2B1P3/3P1N2/PPP2PPP/RNBQK2R w KQkq - 0 1",
     ["e1g1", "c2c3", "b1c3", "c4f7"], "QuietDevOK"),
]


def run_engine(fen: str, movetime: int, hash_mb: int = 128, with_book: bool = False) -> str:
    cmd = (
        f"uci\nsetoption name Hash value {hash_mb}\n"
        f"setoption name OwnBook value {str(with_book).lower()}\nisready\n"
        f"ucinewgame\nposition fen {fen}\neval\ngo movetime {movetime}\n"
    )
    p = subprocess.run(
        [str(ENGINE)],
        cwd=ROOT,
        check=True,
        input=cmd,
        text=True,
        capture_output=True,
        timeout=max(5, movetime // 1000 + 5),
    )
    return scored_move(p.stdout, with_book)


def scored_move(out: str, with_book: bool) -> str:
    if not re.search(r"^info string eval .* nnue$", out, re.MULTILINE):
        raise RuntimeError("Tactics require the bundled NNUE weights")
    if not with_book and re.search(r"^info depth 0 ", out, re.MULTILINE):
        raise RuntimeError("Unexpected book response. Rebuild NetMate before testing.")
    moves = re.findall(r"^bestmove (\S+)", out, re.MULTILINE)
    if len(moves) != 1:
        raise RuntimeError("Expected one UCI bestmove response")
    # The engine can return a fallback move before completing its first search depth.
    if not re.search(r"^info depth \d+ ", out, re.MULTILINE):
        return "(timeout)"
    return moves[0]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--movetime", type=int, default=500)
    ap.add_argument("--workers", type=int, default=min(8, os.cpu_count() or 4))
    ap.add_argument("--hash", type=int, default=128, help="Hash MB per tactics worker")
    ap.add_argument("--with-book", action="store_true", help="Allow book moves as in the original suite")
    args = ap.parse_args()

    if not ENGINE.exists():
        print(f"missing engine binary: {ENGINE}", file=sys.stderr)
        return 2

    hits = 0
    results: list[tuple[str, str, bool, str]] = []

    def job(item: tuple[str, list[str], str]):
        fen, answers, name = item
        bm = run_engine(fen, args.movetime, args.hash, args.with_book)
        return name, bm, bm in answers, ",".join(answers)

    with ThreadPoolExecutor(max_workers=args.workers) as pool:
        futs = [pool.submit(job, item) for item in SUITE]
        for fut in as_completed(futs):
            name, bm, ok, want = fut.result()
            results.append((name, bm, ok, want))

    # Stable print order matching SUITE
    by_name = {r[0]: r for r in results}
    for _, _, name in SUITE:
        name, bm, ok, want = by_name[name]
        hits += int(ok)
        mark = "OK" if ok else "MISS"
        print(f"{mark:4} {name:16} got={bm:8} want={want}")

    n = len(SUITE)
    pct = 100.0 * hits / n
    print("Opening book:", "enabled" if args.with_book else "disabled")
    print(f"Score: {hits}/{n} ({pct:.1f}%) @ {args.movetime}ms ({args.workers} workers)")
    if pct >= 85:
        print("Strength gate: PASS")
        return 0
    if pct >= 70:
        print("Strength gate: MARGINAL")
        return 1
    print("Strength gate: FAIL")
    return 1


if __name__ == "__main__":
    sys.exit(main())
