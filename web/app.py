#!/usr/bin/env python3
"""Localhost web UI to play against NetMate (UCI)."""

from __future__ import annotations

import atexit
import os
import threading
from pathlib import Path

import chess
import chess.engine
from flask import Flask, jsonify, render_template, request

ROOT = Path(__file__).resolve().parents[1]
ENGINE = ROOT / "netmate"
NET = ROOT / "nets" / "ce-chess768.bin"

app = Flask(__name__, template_folder=str(Path(__file__).parent / "templates"))
app.config["TEMPLATES_AUTO_RELOAD"] = True

_lock = threading.Lock()
_board = chess.Board()
_engine: chess.engine.SimpleEngine | None = None
_movetime_ms = 500
_human_white = True


def _ensure_engine() -> chess.engine.SimpleEngine:
    global _engine
    if _engine is not None:
        return _engine
    if not ENGINE.exists():
        raise FileNotFoundError(f"Build the engine first: make engine  (missing {ENGINE})")
    _engine = chess.engine.SimpleEngine.popen_uci(str(ENGINE))
    _engine.configure({"Hash": 128})
    if NET.exists():
        try:
            _engine.configure({"EvalFile": str(NET), "UseNNUE": True})
        except Exception:
            pass
    return _engine


def _shutdown() -> None:
    global _engine
    if _engine is not None:
        _engine.quit()
        _engine = None


atexit.register(_shutdown)


def _state(*, last: str | None = None, thinking: bool = False) -> dict:
    outcome = _board.outcome()
    return {
        "fen": _board.fen(),
        "turn": "w" if _board.turn == chess.WHITE else "b",
        "legal": [m.uci() for m in _board.legal_moves],
        "humanWhite": _human_white,
        "movetimeMs": _movetime_ms,
        "last": last,
        "thinking": thinking,
        "over": outcome is not None,
        "result": outcome.result() if outcome else None,
        "check": _board.is_check(),
        "pgn": _board.fen(),  # client uses fen; history optional
        "sanHistory": _san_history(),
    }


def _san_history() -> list[str]:
    b = chess.Board()
    sans: list[str] = []
    for mv in _board.move_stack:
        sans.append(b.san(mv))
        b.push(mv)
    return sans


@app.get("/")
def index():
    return render_template("index.html")


@app.get("/api/state")
def api_state():
    with _lock:
        return jsonify(_state())


@app.post("/api/new")
def api_new():
    global _board, _human_white, _movetime_ms
    data = request.get_json(force=True, silent=True) or {}
    with _lock:
        _human_white = bool(data.get("humanWhite", True))
        _movetime_ms = int(data.get("movetimeMs", 500))
        _movetime_ms = max(100, min(_movetime_ms, 10000))
        _board = chess.Board()
        st = _state(last="new game")
        # If human is Black, NetMate moves first
        if not _human_white:
            eng = _ensure_engine()
            result = eng.play(_board, chess.engine.Limit(time=_movetime_ms / 1000.0))
            assert result.move
            _board.push(result.move)
            st = _state(last=f"NetMate {result.move.uci()}")
        return jsonify(st)


@app.post("/api/move")
def api_move():
    data = request.get_json(force=True, silent=True) or {}
    uci = (data.get("uci") or "").strip()
    with _lock:
        if _board.is_game_over():
            return jsonify({**_state(), "error": "game over"}), 400
        human_turn = (_board.turn == chess.WHITE) == _human_white
        if not human_turn:
            return jsonify({**_state(), "error": "not your turn"}), 400
        try:
            move = chess.Move.from_uci(uci)
        except ValueError:
            return jsonify({**_state(), "error": "bad move"}), 400
        if move not in _board.legal_moves:
            # Try adding queen promotion if missing
            if len(uci) == 4:
                promo = chess.Move.from_uci(uci + "q")
                if promo in _board.legal_moves:
                    move = promo
                else:
                    return jsonify({**_state(), "error": "illegal"}), 400
            else:
                return jsonify({**_state(), "error": "illegal"}), 400
        _board.push(move)
        if _board.is_game_over():
            return jsonify(_state(last=f"you {move.uci()}"))

        eng = _ensure_engine()
        result = eng.play(_board, chess.engine.Limit(time=_movetime_ms / 1000.0))
        assert result.move
        _board.push(result.move)
        return jsonify(_state(last=f"NetMate {result.move.uci()}"))


@app.post("/api/settings")
def api_settings():
    global _movetime_ms
    data = request.get_json(force=True, silent=True) or {}
    with _lock:
        if "movetimeMs" in data:
            _movetime_ms = max(100, min(int(data["movetimeMs"]), 10000))
        return jsonify(_state())


def main() -> None:
    os.chdir(ROOT)  # so relative EvalFile nets/... resolves if needed
    port = int(os.environ.get("PORT", "8765"))
    print(f"NetMate web play → http://127.0.0.1:{port}")
    print(f"Engine: {ENGINE}")
    app.run(host="127.0.0.1", port=port, debug=False, threaded=True)


if __name__ == "__main__":
    main()
