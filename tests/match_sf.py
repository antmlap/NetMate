#!/usr/bin/env python3
"""Play UCI matches: NetMate vs Stockfish — parallel games to use multi-core + RAM."""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
import threading
import time
from concurrent.futures import ProcessPoolExecutor, as_completed
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ENGINE = str(ROOT / "netmate")
SF = "/usr/local/bin/stockfish"
START = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"


class Engine:
    def __init__(self, path: str, name: str):
        self.name = name
        self.p = subprocess.Popen(
            [path],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            bufsize=1,
        )

    def send(self, cmd: str) -> None:
        assert self.p.stdin
        self.p.stdin.write(cmd + "\n")
        self.p.stdin.flush()

    def expect(self, token: str, timeout: float = 120.0) -> str:
        assert self.p.stdout
        deadline = time.time() + timeout
        buf: list[str] = []
        while time.time() < deadline:
            line = self.p.stdout.readline()
            if not line:
                break
            line = line.rstrip("\n")
            buf.append(line)
            if token in line:
                return "\n".join(buf)
        raise TimeoutError(f"{self.name} waiting for {token}: " + "\n".join(buf[-20:]))

    def bestmove(self, moves: list[str], movetime: int) -> str:
        if moves:
            self.send(f"position fen {START} moves {' '.join(moves)}")
        else:
            self.send(f"position fen {START}")
        self.send(f"go movetime {movetime}")

        result: dict[str, str] = {}

        def reader() -> None:
            assert self.p.stdout
            buf: list[str] = []
            while True:
                line = self.p.stdout.readline()
                if not line:
                    break
                line = line.rstrip("\n")
                buf.append(line)
                if "bestmove" in line:
                    m = re.search(r"bestmove\s+(\S+)", line)
                    result["move"] = m.group(1) if m else ""
                    result["log"] = "\n".join(buf[-30:])
                    return
            result["log"] = "\n".join(buf[-30:])

        t = threading.Thread(target=reader, daemon=True)
        t.start()
        # Skill-limited Stockfish often ignores movetime; allow headroom then force stop.
        initial_wait = max(movetime / 1000.0 + 20.0, 30.0)
        t.join(timeout=initial_wait)
        if "move" not in result:
            try:
                self.send("stop")
            except Exception:
                pass
            t.join(timeout=45.0)
        if "move" not in result or not result["move"]:
            raise TimeoutError(
                f"{self.name} waiting for bestmove: " + result.get("log", "")
            )
        return result["move"]

    def quit(self) -> None:
        try:
            self.send("quit")
        except Exception:
            pass
        try:
            self.p.wait(timeout=2)
        except Exception:
            self.p.kill()


def elo_to_skill(elo: int) -> int:
    skill = int(round((elo - 1350) * 20 / 1500))
    return max(0, min(20, skill))


def classify_loss(board, ce_white: bool, res: str) -> str:
    if res == "1/2-1/2":
        return "draw"
    ce_won = (res == "1-0" and ce_white) or (res == "0-1" and not ce_white)
    if ce_won:
        return "ce_win"
    plies = len(board.move_stack)
    if plies <= 40:
        return "mated_quick"
    try:
        import chess

        vals = {
            chess.PAWN: 1,
            chess.KNIGHT: 3,
            chess.BISHOP: 3,
            chess.ROOK: 5,
            chess.QUEEN: 9,
        }
        mat = 0
        for sq in chess.SQUARES:
            p = board.piece_at(sq)
            if not p or p.piece_type == chess.KING:
                continue
            v = vals.get(p.piece_type, 0)
            mat += v if p.color == chess.WHITE else -v
        ce_mat = mat if ce_white else -mat
        if ce_mat <= -3:
            return "blunder_material"
    except Exception:
        pass
    return "long_game_loss"


def play_one_game(args: tuple) -> dict:
    """Worker: one isolated NetMate+SF process pair (uses 2× hash MB of RAM)."""
    (
        game_idx,
        ce_white,
        movetime,
        elo,
        skill,
        hash_mb,
        max_plies,
        ce_path,
        sf_path,
    ) = args

    import chess  # noqa: WPS433 — imported in worker

    ce = Engine(ce_path, f"NetMate-{game_idx}")
    sf = Engine(sf_path, f"SF-{game_idx}")
    try:
        ce.send("uci")
        ce.expect("uciok")
        ce.send(f"setoption name Hash value {hash_mb}")
        ce.send("isready")
        ce.expect("readyok")
        ce.send("ucinewgame")

        sf.send("uci")
        sf.expect("uciok")
        sf.send(f"setoption name Hash value {hash_mb}")
        sf.send("setoption name Threads value 1")
        if skill is not None:
            sf.send(f"setoption name Skill Level value {skill}")
            sf.send("setoption name UCI_LimitStrength value false")
            label = f"Skill{skill}"
        elif elo is not None:
            sf.send("setoption name UCI_LimitStrength value true")
            sf.send(f"setoption name UCI_Elo value {elo}")
            # Do not also set Skill Level — it fights UCI_Elo and skews the rating target.
            label = f"Elo{elo}"
        else:
            sf.send("setoption name Skill Level value 8")
            label = "Skill8"
        sf.send("isready")
        sf.expect("readyok")
        sf.send("ucinewgame")

        board = chess.Board()
        moves: list[str] = []
        res = "1/2-1/2"
        kind = "draw"

        for ply in range(max_plies):
            white_turn = ply % 2 == 0
            use_ce = (white_turn and ce_white) or ((not white_turn) and (not ce_white))
            eng = ce if use_ce else sf
            mv = eng.bestmove(moves, movetime)
            if mv in ("0000", "(none)"):
                break
            moves.append(mv)
            try:
                board.push_uci(mv)
            except Exception:
                kind = "illegal"
                break
            if board.is_game_over():
                res = board.result(claim_draw=True)
                kind = classify_loss(board, ce_white, res)
                break
        else:
            res = "1/2-1/2"
            kind = "draw"

        if res == "1-0":
            pts = 1.0 if ce_white else 0.0
        elif res == "0-1":
            pts = 0.0 if ce_white else 1.0
        else:
            pts = 0.5

        return {
            "game": game_idx + 1,
            "ce_white": ce_white,
            "res": res,
            "pts": pts,
            "kind": kind,
            "plies": len(board.move_stack),
            "label": label,
        }
    finally:
        ce.quit()
        sf.quit()


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--games", type=int, default=10)
    ap.add_argument("--movetime", type=int, default=400)
    ap.add_argument("--elo", type=int, default=None)
    ap.add_argument("--skill", type=int, default=None)
    ap.add_argument(
        "--workers",
        type=int,
        default=max(1, min(6, (os.cpu_count() or 4) // 2)),
        help="Parallel games (each uses 2 engines × --hash MB RAM)",
    )
    ap.add_argument(
        "--hash",
        type=int,
        default=512,
        help="Hash MB per engine (default 512; 6 workers × 2 × 512MB ≈ 6GB)",
    )
    ap.add_argument("--max-plies", type=int, default=160)
    args = ap.parse_args()

    if args.elo is None and args.skill is None:
        args.elo = 1800

    if not Path(ENGINE).exists():
        print("missing ./netmate", file=sys.stderr)
        return 2

    try:
        import chess  # noqa: F401
    except ImportError:
        subprocess.check_call([sys.executable, "-m", "pip", "install", "chess", "-q"])

    # Stay under ~12GB for engine hash on an 18GB machine
    est_gb = args.workers * 2 * args.hash / 1024.0
    if est_gb > 12:
        print(
            f"warning: estimated hash RAM ~{est_gb:.1f}GB "
            f"({args.workers} workers × 2 × {args.hash}MB); capping workers",
            flush=True,
        )
        while args.workers > 1 and args.workers * 2 * args.hash / 1024.0 > 12:
            args.workers -= 1

    jobs = []
    for g in range(args.games):
        jobs.append(
            (
                g,
                g % 2 == 0,
                args.movetime,
                args.elo,
                args.skill,
                args.hash,
                args.max_plies,
                ENGINE,
                SF,
            )
        )

    print(
        f"Running {args.games} games with {args.workers} workers, "
        f"{args.hash}MB hash/engine (~{args.workers * 2 * args.hash}MB total hash)",
        flush=True,
    )

    score = 0.0
    taxonomy: dict[str, int] = {}
    label = ""
    results: list[dict] = []

    t0 = time.time()
    with ProcessPoolExecutor(max_workers=args.workers) as pool:
        futs = {pool.submit(play_one_game, job): job[0] for job in jobs}
        for fut in as_completed(futs):
            r = fut.result()
            results.append(r)
            score += r["pts"]
            taxonomy[r["kind"]] = taxonomy.get(r["kind"], 0) + 1
            label = r["label"]
            side = "White" if r["ce_white"] else "Black"
            print(
                f"Game {r['game']}: NetMate as {side} → {r['res']} "
                f"(NetMate +{r['pts']}) [{r['kind']}, {r['plies']} plies]",
                flush=True,
            )

    elapsed = time.time() - t0
    print(
        f"\nCE vs SF@{label}: {score}/{args.games} ({100 * score / args.games:.1f}%) "
        f"@ {args.movetime}ms/move"
    )
    print("Taxonomy:", ", ".join(f"{k}={v}" for k, v in sorted(taxonomy.items())))
    print(f"Wall time: {elapsed:.1f}s ({args.workers} workers)")
    return 0


if __name__ == "__main__":
    # Required on macOS for ProcessPoolExecutor spawn
    sys.exit(main())
