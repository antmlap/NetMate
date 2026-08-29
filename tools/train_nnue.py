#!/usr/bin/env python3
"""Generate SF-labeled Chess768 training data and train a small NNUE.

Outputs nets/ce-trained.bin in Tuna-compatible quantized format.
Requires: pip install torch chess (use project .venv).
"""

from __future__ import annotations

import argparse
import random
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SF = "/usr/local/bin/stockfish"

# Seed openings (UCI move strings)
SEEDS = [
    "",
    "e2e4 e7e5",
    "e2e4 c7c5",
    "d2d4 d7d5",
    "d2d4 g8f6",
    "e2e4 e7e6",
    "e2e4 c7c6",
    "c2c4 e7e5",
    "g1f3 d7d5",
    "e2e4 e7e5 g1f3 b8c6 f1b5",
    "e2e4 e7e5 g1f3 b8c6 f1c4",
    "e2e4 c7c5 g1f3 d7d6 d2d4",
    "d2d4 g8f6 c2c4 e7e6",
    "d2d4 g8f6 c2c4 g7g6",
]


def sf_label_batch(fens: list[str], depth: int = 8) -> list[float]:
    import chess
    import chess.engine

    eng = chess.engine.SimpleEngine.popen_uci(SF)
    eng.configure({"Threads": 1, "Hash": 64})
    out: list[float] = []
    for fen in fens:
        board = chess.Board(fen)
        info = eng.analyse(board, chess.engine.Limit(depth=depth))
        sc = info["score"].white()
        if sc.is_mate():
            m = sc.mate()
            cp = 10000 if m and m > 0 else -10000
        else:
            cp = sc.score() or 0
        # Clamp & scale to roughly [-1, 1] for training (400cp = 1.0 like SCALE)
        out.append(max(-1.5, min(1.5, cp / 400.0)))
    eng.quit()
    return out


def features_chess768(board) -> tuple[list[int], list[int]]:
    """Active feature indices for white/black perspectives."""
    import chess

    white_feats: list[int] = []
    black_feats: list[int] = []
    # Map python-chess piece to Chess768 type 0..11
    for sq in chess.SQUARES:
        p = board.piece_at(sq)
        if not p:
            continue
        pt = p.piece_type - 1  # PAWN=1 -> 0
        base = pt + (0 if p.color == chess.WHITE else 6)
        white_feats.append(base * 64 + sq)
        flipped = sq ^ 56
        flipped_pt = (base + 6) % 12
        black_feats.append(flipped_pt * 64 + flipped)
    return white_feats, black_feats


def generate_fens(n: int) -> list[str]:
    import chess

    fens: list[str] = []
    rng = random.Random(42)
    while len(fens) < n:
        board = chess.Board()
        seed = rng.choice(SEEDS)
        if seed:
            for mv in seed.split():
                board.push_uci(mv)
        plies = rng.randint(0, 40)
        for _ in range(plies):
            moves = list(board.legal_moves)
            if not moves:
                break
            board.push(rng.choice(moves))
            if board.is_game_over():
                break
        if not board.is_game_over():
            fens.append(board.fen())
    return fens


def train(fens: list[str], labels: list[float], epochs: int, out_path: Path) -> None:
    import torch
    import torch.nn as nn

    H = 128
    QA, QB, SCALE = 255, 64, 400

    class Net(nn.Module):
        def __init__(self):
            super().__init__()
            self.l0 = nn.Linear(768, H, bias=True)
            self.l1 = nn.Linear(2 * H, 1, bias=True)

        def forward(self, w_idx, b_idx, stm_white: bool):
            # Sparse accumulate via embedding-style index_add
            # Batch size 1 for simplicity in this trainer
            raise NotImplementedError

    # Dense feature vectors for training (simpler / small data)
    import chess

    Xs_w = []
    Xs_b = []
    ys = []
    stms = []
    for fen, y in zip(fens, labels):
        board = chess.Board(fen)
        w = torch.zeros(768)
        b = torch.zeros(768)
        wf, bf = features_chess768(board)
        for i in wf:
            w[i] = 1.0
        for i in bf:
            b[i] = 1.0
        Xs_w.append(w)
        Xs_b.append(b)
        # Label is white-relative; convert to STM-relative for Tuna layout
        stm_w = board.turn == chess.WHITE
        ys.append(y if stm_w else -y)
        stms.append(1.0 if stm_w else 0.0)

    Xw = torch.stack(Xs_w)
    Xb = torch.stack(Xs_b)
    Y = torch.tensor(ys, dtype=torch.float32).unsqueeze(1)
    Stm = torch.tensor(stms, dtype=torch.float32).unsqueeze(1)

    l0 = nn.Linear(768, H, bias=True)
    l1 = nn.Linear(2 * H, 1, bias=True)
    opt = torch.optim.Adam(list(l0.parameters()) + list(l1.parameters()), lr=1e-3)

    def forward(xw, xb, stm):
        hw = torch.clamp(l0(xw), 0, 1)
        hb = torch.clamp(l0(xb), 0, 1)
        # SCReLU ≈ clamp^2 during train use clamp for stability then square
        hw = hw * hw
        hb = hb * hb
        # STM first
        h = torch.where(stm > 0.5, torch.cat([hw, hb], dim=1), torch.cat([hb, hw], dim=1))
        return l1(h)

    for ep in range(epochs):
        opt.zero_grad()
        pred = forward(Xw, Xb, Stm)
        loss = torch.mean((pred - Y) ** 2)
        loss.backward()
        opt.step()
        if ep % 20 == 0 or ep == epochs - 1:
            print(f"epoch {ep} loss={loss.item():.5f}")

    # Quantize like Tuna: l0 * QA, l1 * QB, bias l1 * QA*QB
    with torch.no_grad():
        l0w = (l0.weight.t().contiguous() * QA).round().clamp(-32767, 32767).to(torch.int16)
        # nn.Linear weight is [out, in]; Tuna stores feature-major [in, out] = weight.T
        l0b = (l0.bias * QA).round().clamp(-32767, 32767).to(torch.int16)
        l1w = (l1.weight.view(-1) * QB).round().clamp(-32767, 32767).to(torch.int16)
        l1b = (l1.bias * QA * QB).round().clamp(-32767, 32767).to(torch.int16)

    raw = l0w.numpy().tobytes() + l0b.numpy().tobytes() + l1w.numpy().tobytes() + l1b.numpy().tobytes()
    # Pad to 197440 like Tuna files
    raw = raw + b"\x00" * max(0, 197440 - len(raw))
    out_path.write_bytes(raw[:197440])
    print(f"wrote {out_path} ({out_path.stat().st_size} bytes)")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--positions", type=int, default=4000)
    ap.add_argument("--epochs", type=int, default=120)
    ap.add_argument("--depth", type=int, default=6)
    ap.add_argument("--out", type=Path, default=ROOT / "nets" / "ce-trained.bin")
    args = ap.parse_args()

    print(f"generating {args.positions} FENs…")
    fens = generate_fens(args.positions)
    print(f"labeling with SF depth {args.depth}…")
    # batch label in chunks
    labels: list[float] = []
    chunk = 64
    for i in range(0, len(fens), chunk):
        labels.extend(sf_label_batch(fens[i : i + chunk], args.depth))
        print(f"  labeled {min(i + chunk, len(fens))}/{len(fens)}")
    print("training…")
    train(fens, labels, args.epochs, args.out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
