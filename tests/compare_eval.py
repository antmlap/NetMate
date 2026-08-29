#!/usr/bin/env python3
"""Compare NetMate static eval vs Stockfish on diagnostic FENs (Texel-style gate)."""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ENGINE = ROOT / "netmate"
SF = Path("/usr/local/bin/stockfish")

# FEN, label, max |NetMate - SF| centipawns (white-relative). Mate positions use SF mate→skip delta.
FENS = [
    ("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", "startpos", 50),
    ("rnb1k2r/1pqpbppp/p3p3/2pnP3/8/2N1BN2/PPP2PPP/R2QKB1R w KQkq - 0 8", "Nd5 hang", 120),
    ("r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4", "scholar", 400),
    ("r2qkb1r/pp2nppp/3p4/2pNN1B1/2BnP3/3P4/PPP2PPP/R2QK2R w KQkq - 0 1", "FamousNf6", 200),
    ("r1bqk2r/pppp1ppp/2n2n2/2b1p3/2B1P3/3P1N2/PPP2PPP/RNBQK2R w KQkq - 0 1", "Italian", 60),
]


def ce_eval(fen: str) -> int | None:
    cmd = f"uci\nisready\nposition fen {fen}\neval\nquit\n"
    p = subprocess.run([str(ENGINE)], input=cmd, text=True, capture_output=True, timeout=5)
    for line in (p.stdout + p.stderr).splitlines():
        m = re.search(r"eval cp (-?\d+)", line)
        if m:
            return int(m.group(1))
    return None


def sf_scores(fens: list[tuple[str, str, int]], depth: int) -> dict[str, int | None]:
    """Keep SF alive across positions so stdin EOF does not abort search."""
    if not SF.exists():
        return {label: None for _, label, _ in fens}
    p = subprocess.Popen(
        [str(SF)],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        bufsize=1,
    )
    assert p.stdin and p.stdout

    def send(cmd: str) -> None:
        p.stdin.write(cmd + "\n")
        p.stdin.flush()

    send("uci")
    send("isready")
    while True:
        line = p.stdout.readline()
        if not line or "readyok" in line:
            break

    out: dict[str, int | None] = {}
    for fen, label, _ in fens:
        send(f"position fen {fen}")
        send(f"go depth {depth}")
        score: int | None = None
        while True:
            line = p.stdout.readline()
            if not line:
                break
            if "score mate" in line:
                m = re.search(r"score mate (-?\d+)", line)
                if m:
                    # Encode mates as large cp for display only.
                    mate = int(m.group(1))
                    score = 30000 - abs(mate) if mate > 0 else -30000 + abs(mate)
            elif "score cp" in line and "bound" not in line:
                m = re.search(r"score cp (-?\d+)", line)
                if m:
                    score = int(m.group(1))
            if "bestmove" in line:
                break
        out[label] = score

    send("quit")
    try:
        p.wait(timeout=3)
    except subprocess.TimeoutExpired:
        p.kill()
    return out


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--sf-depth", type=int, default=12)
    args = ap.parse_args()

    if not ENGINE.exists():
        print(f"missing {ENGINE}", file=sys.stderr)
        return 2

    sf_map = sf_scores(FENS, args.sf_depth)
    fails = 0
    print(f"{'label':<14} {'NetMate':>6} {'SF':>6} {'delta':>6} {'limit':>6}  ok")
    for fen, label, limit in FENS:
        ce = ce_eval(fen)
        sf = sf_map.get(label)
        if ce is None:
            print(f"{label}: NetMate eval failed")
            fails += 1
            continue
        if sf is None:
            print(f"{label}: SF unavailable")
            continue
        # Skip mate-coded SF scores for pass/fail gate.
        if abs(sf) >= 29000:
            print(f"{label:<14} {ce:>6} {'mate':>6} {'—':>6} {limit:>6}  skip")
            continue
        delta = abs(ce - sf)
        ok = delta <= limit
        if not ok:
            fails += 1
        mark = "OK" if ok else "FAIL"
        print(f"{label:<14} {ce:>6} {sf:>6} {delta:>6} {limit:>6}  {mark}")

    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
