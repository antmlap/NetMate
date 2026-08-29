#!/usr/bin/env python3
"""Fine-tune an existing Tuna-format Chess768 net on SF labels."""

from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SF = "/usr/local/bin/stockfish"
H = 128
QA, QB = 255, 64

SEEDS = [
    "",
    "e2e4 e7e5",
    "e2e4 c7c5",
    "d2d4 d7d5",
    "d2d4 g8f6",
    "e2e4 e7e6",
    "e2e4 c7c6",
    "c2c4 e7e5",
    "e2e4 e7e5 g1f3 b8c6 f1b5",
    "e2e4 e7e5 g1f3 b8c6 f1c4",
    "e2e4 c7c5 g1f3 d7d6 d2d4",
    "d2d4 g8f6 c2c4 e7e6",
    "d2d4 g8f6 c2c4 g7g6",
    "e2e4 e7e5 g1f3 b8c6 b1c3 g8f6",
]


def load_quantised(path: Path):
    import torch

    raw = path.read_bytes()
    off = 0

    def take(n):
        nonlocal off
        b = raw[off : off + n]
        off += n
        return b

    l0w = torch.tensor(
        list(struct.unpack(f"<{768 * H}h", take(768 * H * 2))), dtype=torch.float32
    ).reshape(768, H)
    l0b = torch.tensor(list(struct.unpack(f"<{H}h", take(H * 2))), dtype=torch.float32)
    l1w = torch.tensor(list(struct.unpack(f"<{2 * H}h", take(2 * H * 2))), dtype=torch.float32)
    l1b = torch.tensor(list(struct.unpack("<h", take(2))), dtype=torch.float32)
    # Dequantize
    return l0w / QA, l0b / QA, l1w / QB, l1b / (QA * QB)


def save_quantised(path: Path, l0w, l0b, l1w, l1b):
    import torch

    q0w = (l0w * QA).round().clamp(-32767, 32767).to(torch.int16).numpy().tobytes()
    q0b = (l0b * QA).round().clamp(-32767, 32767).to(torch.int16).numpy().tobytes()
    q1w = (l1w * QB).round().clamp(-32767, 32767).to(torch.int16).numpy().tobytes()
    q1b = (l1b * QA * QB).round().clamp(-32767, 32767).to(torch.int16).numpy().tobytes()
    raw = q0w + q0b + q1w + q1b
    raw = raw + b"\x00" * max(0, 197440 - len(raw))
    path.write_bytes(raw[:197440])


def features(board):
    import chess
    import torch

    w = torch.zeros(768)
    b = torch.zeros(768)
    for sq in chess.SQUARES:
        p = board.piece_at(sq)
        if not p:
            continue
        pt = p.piece_type - 1
        base = pt + (0 if p.color == chess.WHITE else 6)
        w[base * 64 + sq] = 1.0
        flipped = sq ^ 56
        flipped_pt = (base + 6) % 12
        b[flipped_pt * 64 + flipped] = 1.0
    return w, b, board.turn == chess.WHITE


def generate_fens(n: int):
    import chess

    fens = []
    rng = random.Random(7)
    while len(fens) < n:
        board = chess.Board()
        seed = rng.choice(SEEDS)
        if seed:
            for mv in seed.split():
                try:
                    board.push_uci(mv)
                except ValueError:
                    break
        for _ in range(rng.randint(0, 50)):
            moves = list(board.legal_moves)
            if not moves or board.is_game_over():
                break
            board.push(rng.choice(moves))
        if not board.is_game_over():
            fens.append(board.fen())
    return fens


def label_fens(fens, depth: int):
    import chess
    import chess.engine

    eng = chess.engine.SimpleEngine.popen_uci(SF)
    eng.configure({"Threads": 1, "Hash": 128})
    out = []
    for i, fen in enumerate(fens):
        board = chess.Board(fen)
        info = eng.analyse(board, chess.engine.Limit(depth=depth))
        sc = info["score"].white()
        if sc.is_mate():
            m = sc.mate() or 1
            cp = 8000 if m > 0 else -8000
        else:
            cp = sc.score() or 0
        out.append(max(-2.0, min(2.0, cp / 400.0)))
        if (i + 1) % 100 == 0:
            print(f"  labeled {i + 1}/{len(fens)}", flush=True)
    eng.quit()
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", type=Path, default=ROOT / "nets" / "ce-chess768.bin")
    ap.add_argument("--out", type=Path, default=ROOT / "nets" / "ce-finetuned.bin")
    ap.add_argument("--positions", type=int, default=6000)
    ap.add_argument("--epochs", type=int, default=80)
    ap.add_argument("--depth", type=int, default=8)
    ap.add_argument("--lr", type=float, default=3e-4)
    args = ap.parse_args()

    import torch
    import torch.nn as nn
    import chess

    print(f"loading base {args.base}")
    l0w0, l0b0, l1w0, l1b0 = load_quantised(args.base)

    l0 = nn.Linear(768, H, bias=True)
    l1 = nn.Linear(2 * H, 1, bias=True)
    with torch.no_grad():
        l0.weight.copy_(l0w0.t())
        l0.bias.copy_(l0b0)
        l1.weight.copy_(l1w0.view(1, -1))
        l1.bias.copy_(l1b0)

    print(f"generating {args.positions} FENs…")
    fens = generate_fens(args.positions)
    print(f"labeling SF depth {args.depth}…")
    labels = label_fens(fens, args.depth)

    Xw, Xb, Y, Stm = [], [], [], []
    for fen, y in zip(fens, labels):
        board = chess.Board(fen)
        w, b, stm_w = features(board)
        Xw.append(w)
        Xb.append(b)
        # STM-relative target
        Y.append(y if stm_w else -y)
        Stm.append(1.0 if stm_w else 0.0)

    Xw = torch.stack(Xw)
    Xb = torch.stack(Xb)
    Y = torch.tensor(Y).unsqueeze(1)
    Stm = torch.tensor(Stm).unsqueeze(1)

    opt = torch.optim.Adam(list(l0.parameters()) + list(l1.parameters()), lr=args.lr)

    def forward(xw, xb, stm):
        hw = torch.clamp(l0(xw), 0, 1)
        hb = torch.clamp(l0(xb), 0, 1)
        hw, hb = hw * hw, hb * hb
        h = torch.where(stm > 0.5, torch.cat([hw, hb], 1), torch.cat([hb, hw], 1))
        return l1(h)

    print("fine-tuning…")
    for ep in range(args.epochs):
        opt.zero_grad()
        pred = forward(Xw, Xb, Stm)
        # Mix MSE on eval + keep close to base (small L2 on deltas)
        loss = torch.mean((pred - Y) ** 2)
        loss.backward()
        opt.step()
        if ep % 10 == 0 or ep == args.epochs - 1:
            print(f"epoch {ep} loss={loss.item():.5f}", flush=True)

    with torch.no_grad():
        save_quantised(
            args.out,
            l0.weight.t().contiguous(),
            l0.bias.contiguous(),
            l1.weight.view(-1).contiguous(),
            l1.bias.contiguous(),
        )
    print(f"wrote {args.out}")


if __name__ == "__main__":
    main()
