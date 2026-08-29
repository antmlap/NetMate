#!/usr/bin/env python3
"""Diagnose NetMate material blunders vs Stockfish Skill 5."""

from __future__ import annotations

import json
import sys
import traceback
from pathlib import Path

import chess
import chess.engine

ROOT = Path(__file__).resolve().parents[1]
ENGINE = str(ROOT / "netmate")
SF = "/usr/local/bin/stockfish"
OUT_JSON = ROOT / "tests" / "_blunder_raw.json"

PIECE_VAL = {
    chess.PAWN: 1,
    chess.KNIGHT: 3,
    chess.BISHOP: 3,
    chess.ROOK: 5,
    chess.QUEEN: 9,
}

BOOK_LINES = [
    "e2e4 e7e5 g1f3 b8c6 f1b5 a7a6 b5a4 g8f6 e1g1",
    "e2e4 e7e5 g1f3 b8c6 f1b5 a7a6 b5a4 b7b5 a4b3",
    "e2e4 e7e5 g1f3 b8c6 f1c4 g8f6 d2d3 f8c5 e1g1",
    "e2e4 e7e5 g1f3 b8c6 f1c4 g8f6 d2d3 f8c5 b1c3",
    "e2e4 e7e5 g1f3 b8c6 f1c4 g8f6 d2d3 f8c5 c2c3",
    "e2e4 e7e5 g1f3 b8c6 f1c4 f8c5 c2c3 g8f6",
    "e2e4 e7e5 g1f3 b8c6 f1c4 f8c5 c2c3 g8f6 d2d3",
    "e2e4 e7e5 g1f3 b8c6 f1c4 f8c5 c2c3 g8f6 d2d4",
    "e2e4 e7e5 g1f3 b8c6 d2d4 e5d4 f3d4",
    "e2e4 e7e5 g1f3 g8f6 f3e5 d7d6 e5f3 f6e4",
    "e2e4 e7e5 g1f3 d7d5 e4d5",
    "e2e4 e7e5 g1f3 d7d5 f3e5",
    "e2e4 e7e5 b1c3 g8f6 f2f4 d7d5",
    "e2e4 c7c5 g1f3 d7d6 d2d4 c5d4 f3d4 g8f6 b1c3",
    "e2e4 c7c5 g1f3 b8c6 d2d4 c5d4 f3d4 g8f6 b1c3",
    "e2e4 c7c5 g1f3 e7e6 d2d4 c5d4 f3d4 a7a6",
    "e2e4 c7c6 d2d4 d7d5 b1c3 d5e4 c3e4",
    "e2e4 e7e6 d2d4 d7d5 b1c3 g8f6",
    "e2e4 e7e6 d2d4 d7d5 e4e5 c7c5",
    "e2e4 d7d5 e4d5 d8d5 b1c3 d5a5",
    "e2e4 g8f6 e4e5 f6d5 d2d4 d7d6",
    "e2e4 g7g6 d2d4 f8g7 b1c3",
    "d2d4 d7d5 c2c4 e7e6 b1c3 g8f6",
    "d2d4 d7d5 c2c4 c7c6 g1f3 g8f6",
    "d2d4 d7d5 g1f3 g8f6 c2c4 e7e6",
    "d2d4 g8f6 c2c4 e7e6 b1c3 f8b4",
    "d2d4 g8f6 c2c4 g7g6 b1c3 f8g7",
    "d2d4 g8f6 c2c4 e7e6 g1f3 b7b6",
    "d2d4 g8f6 g1f3 e7e6 c2c4",
    "d2d4 d7d5 c2c4 d5c4 e2e3",
    "d2d4 e7e6 c2c4 d7d5 b1c3",
    "d2d4 f7f5 g1f3 g8f6 c2c4",
    "g1f3 d7d5 d2d4 g8f6 c2c4",
    "g1f3 g8f6 c2c4 g7g6",
    "g1f3 c7c5 c2c4 b8c6",
    "c2c4 e7e5 b1c3 g8f6",
    "c2c4 c7c5 g1f3 b8c6",
    "c2c4 g8f6 b1c3 e7e5",
    "e2e4 e7e5",
    "e2e4 c7c5",
    "e2e4 e7e6",
    "e2e4 c7c6",
    "d2d4 d7d5",
    "d2d4 g8f6",
    "g1f3 d7d5",
    "g1f3 g8f6",
    "c2c4 e7e5",
    "c2c4 c7c5",
]


def mat(board: chess.Board, color: chess.Color) -> int:
    t = 0
    for sq, p in board.piece_map().items():
        if p.piece_type == chess.KING or p.color != color:
            continue
        t += PIECE_VAL[p.piece_type]
    return t


def piece_hanging(board: chess.Board, sq: int) -> bool:
    p = board.piece_at(sq)
    if not p or p.piece_type == chess.KING:
        return False
    attackers = board.attackers(not p.color, sq)
    if not attackers:
        return False
    defenders = board.attackers(p.color, sq)
    if not defenders:
        return True
    for a in attackers:
        ap = board.piece_at(a)
        if ap and PIECE_VAL.get(ap.piece_type, 99) < PIECE_VAL[p.piece_type]:
            return True
    return False


def newly_hanging(before: chess.Board, after: chess.Board, color: chess.Color) -> list[str]:
    out = []
    for sq, p in after.piece_map().items():
        if p.color != color or p.piece_type == chess.KING:
            continue
        if piece_hanging(after, sq) and not piece_hanging(before, sq):
            sym = chess.piece_name(p.piece_type)[0].upper()
            if p.piece_type == chess.KNIGHT:
                sym = "N"
            out.append(f"{sym}@{chess.square_name(sq)}")
    return out


def book_prefix_len(moves: list[str]) -> int:
    best = 0
    for line in BOOK_LINES:
        toks = line.split()
        n = 0
        for a, b in zip(toks, moves):
            if a != b:
                break
            n += 1
        best = max(best, n)
    return best


def move_was_book(moves_before: list[str], uci: str) -> bool:
    seq = moves_before + [uci]
    for line in BOOK_LINES:
        toks = line.split()
        if len(seq) <= len(toks) and toks[: len(seq)] == seq:
            return True
    return False


def diagnose_moves(moves: list[str], ce_white: bool) -> dict | None:
    """First ply where NetMate non-king material drops by >=3.

    If the drop is on SF's capture, attribute blunder to NetMate's previous move.
    """
    board = chess.Board()
    ce_color = chess.WHITE if ce_white else chess.BLACK
    prev = mat(board, ce_color)
    history: list[dict] = []  # per-ply records

    for i, uci in enumerate(moves):
        mover_is_ce = board.turn == ce_color
        fen_before = board.fen()
        before = board.copy(stack=False)
        mv = chess.Move.from_uci(uci)
        board.push(mv)
        cur = mat(board, ce_color)
        drop = prev - cur
        hang_moved = False
        left = []
        if mover_is_ce:
            hang_moved = piece_hanging(board, mv.to_square)
            left = newly_hanging(before, board, ce_color)
        history.append(
            {
                "ply": i + 1,
                "uci": uci,
                "ce_move": mover_is_ce,
                "fen_before": fen_before,
                "mat_before": prev,
                "mat_after": cur,
                "drop": drop,
                "hanging_moved": hang_moved,
                "left_en_prise": left,
                "in_book": move_was_book(moves[:i], uci) if mover_is_ce else False,
            }
        )
        if drop >= 3:
            # Attribute to NetMate move: this ply if NetMate moved, else previous NetMate move
            if mover_is_ce:
                bl = history[-1]
                cause = "ce_move_lost_material"
            else:
                # Find last NetMate move
                ce_hist = [h for h in history[:-1] if h["ce_move"]]
                if not ce_hist:
                    bl = history[-1]
                    cause = "sf_capture_no_prior_ce"
                else:
                    bl = ce_hist[-1]
                    cause = "ce_left_piece_taken"
            return {
                "drop_ply": i + 1,
                "drop_uci": uci,
                "drop_on_ce_move": mover_is_ce,
                "mat_before_drop": prev,
                "mat_after_drop": cur,
                "drop": drop,
                "cause": cause,
                "ce_blunder_uci": bl["uci"],
                "fen_before_ce": bl["fen_before"],
                "mat_before_ce": bl["mat_before"],
                "mat_after_ce": bl["mat_after"],
                "hanging_moved": bl["hanging_moved"],
                "left_en_prise": bl["left_en_prise"],
                "in_book": bl["in_book"],
                "book_prefix": book_prefix_len(moves),
                "san_context": moves[max(0, i - 6) : i + 1],
            }
        prev = cur
    return None


def play_one(ce, sf, ce_white: bool, movetime_ms: int, max_plies: int = 90) -> dict:
    board = chess.Board()
    limit = chess.engine.Limit(time=movetime_ms / 1000.0)
    moves: list[str] = []
    ce_color = chess.WHITE if ce_white else chess.BLACK

    while not board.is_game_over(claim_draw=True) and len(moves) < max_plies:
        use_ce = board.turn == ce_color
        eng = ce if use_ce else sf
        try:
            # Skill-limited SF sometimes ignores movetime; hard timeout via engine protocol
            result = eng.play(board, limit)
        except Exception as e:
            return {
                "ce_white": ce_white,
                "result": "error",
                "error": repr(e),
                "moves": moves,
                "plies": len(moves),
            }
        if result.move is None:
            break
        moves.append(result.move.uci())
        board.push(result.move)

        # Early stop if NetMate already down a rook+ for decisive taxonomy
        if mat(board, ce_color) <= mat(board, not ce_color) - 5 and len(moves) >= 20:
            # finish if game over soon anyway; else mark as lost on material
            pass

    if board.is_game_over(claim_draw=True):
        res = board.result(claim_draw=True)
    else:
        # adjudicate by material
        diff = mat(board, ce_color) - mat(board, not ce_color)
        if diff <= -3:
            res = "0-1" if ce_white else "1-0"
        elif diff >= 3:
            res = "1-0" if ce_white else "0-1"
        else:
            res = "1/2-1/2"

    if res == "1-0":
        pts = 1.0 if ce_white else 0.0
    elif res == "0-1":
        pts = 0.0 if ce_white else 1.0
    else:
        pts = 0.5

    blunder = diagnose_moves(moves, ce_white) if pts < 1.0 else None

    # Also find first NetMate move that hung a piece worth >=3 even if not yet taken
    hung = None
    if pts < 1.0:
        b = chess.Board()
        for i, uci in enumerate(moves):
            if b.turn != ce_color:
                b.push_uci(uci)
                continue
            before = b.copy(stack=False)
            fen = b.fen()
            mv = chess.Move.from_uci(uci)
            b.push(mv)
            left = newly_hanging(before, b, ce_color)
            hang_m = piece_hanging(b, mv.to_square)
            # value of hanging pieces
            val = 0
            if hang_m:
                p = b.piece_at(mv.to_square)
                if p:
                    val += PIECE_VAL[p.piece_type]
            for item in left:
                name = item.split("@")[0]
                val += {"P": 1, "N": 3, "B": 3, "R": 5, "Q": 9}.get(name, 0)
            if val >= 3:
                hung = {
                    "ply": i + 1,
                    "uci": uci,
                    "fen_before": fen,
                    "hanging_moved": hang_m,
                    "left_en_prise": left,
                    "hang_value": val,
                    "in_book": move_was_book(moves[:i], uci),
                }
                break

    return {
        "ce_white": ce_white,
        "result": res,
        "ce_pts": pts,
        "moves": moves,
        "plies": len(moves),
        "final_fen": board.fen(),
        "book_prefix": book_prefix_len(moves),
        "blunder": blunder,
        "first_hang": hung,
        "final_ce_mat": mat(board, ce_color),
        "final_opp_mat": mat(board, not ce_color),
    }


def main() -> int:
    print("NetMate vs SF Skill 5 @ 300ms — diagnosis run", flush=True)
    ce = chess.engine.SimpleEngine.popen_uci(ENGINE)
    sf = chess.engine.SimpleEngine.popen_uci(SF)
    results = []
    try:
        ce.configure({"Hash": 96})
        sf.configure(
            {"Hash": 96, "Threads": 1, "Skill Level": 5, "UCI_LimitStrength": False}
        )

        for g in range(3):
            ce_white = g % 2 == 0
            print(
                f"\n=== Game {g+1}: NetMate as {'White' if ce_white else 'Black'} ===",
                flush=True,
            )
            r = play_one(ce, sf, ce_white, 300, max_plies=80)
            results.append(r)
            # checkpoint after each game
            OUT_JSON.write_text(json.dumps(results, indent=2))
            print(
                f"Result {r['result']} NetMate+{r['ce_pts']} plies={r['plies']} "
                f"mat NetMate {r['final_ce_mat']} vs {r['final_opp_mat']} "
                f"book_prefix={r['book_prefix']}",
                flush=True,
            )
            if r.get("blunder"):
                b = r["blunder"]
                print(
                    f"  DROP@{b['drop_ply']} {b['drop_uci']} "
                    f"{b['mat_before_drop']}→{b['mat_after_drop']} "
                    f"cause={b['cause']}",
                    flush=True,
                )
                print(
                    f"  NetMate blunder {b['ce_blunder_uci']} FEN={b['fen_before_ce']}",
                    flush=True,
                )
                print(
                    f"  hanging_moved={b['hanging_moved']} "
                    f"left_en_prise={b['left_en_prise']} in_book={b['in_book']}",
                    flush=True,
                )
            if r.get("first_hang"):
                h = r["first_hang"]
                print(
                    f"  FIRST HANG ply {h['ply']} {h['uci']} val={h['hang_value']} "
                    f"moved={h['hanging_moved']} left={h['left_en_prise']} "
                    f"book={h['in_book']}",
                    flush=True,
                )
                print(f"  FEN={h['fen_before']}", flush=True)
            if r.get("error"):
                print("  ERROR", r["error"], flush=True)

        print(f"\nWrote {OUT_JSON}", flush=True)
        return 0
    except Exception:
        traceback.print_exc()
        OUT_JSON.write_text(json.dumps(results, indent=2))
        return 1
    finally:
        try:
            ce.quit()
        except Exception:
            pass
        try:
            sf.quit()
        except Exception:
            pass


if __name__ == "__main__":
    sys.exit(main())
