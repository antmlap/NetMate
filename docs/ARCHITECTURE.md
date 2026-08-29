# Architecture

NetMate is a **search + neural evaluation** pipeline: a bitboard game-tree search calls a fast leaf scorer (quantized neural network, or classical handcrafted eval as fallback) millions of times per second under a wall-clock budget.

## Pipeline

```
UCI (go) → search thread
         → iterative deepening
         → α–β / TT / pruning / LMR
         → quiescence (SEE)
         → evaluate() ──► NNUE inference  or  PeSTO HCE
         → bestmove
```

## Layout

| Path | Role |
|------|------|
| `include/types.hpp` | Colors, pieces, squares, compact `Move` |
| `board` | Make/unmake, Zobrist keys, repetition / 50-move |
| `movegen` | Attack tables, legal generation, **SEE** |
| `nnue` | Quantized Chess768 **CPU inference** |
| `eval` | Dispatch NNUE ↔ handcrafted PeSTO eval |
| `tt` | Depth-preferred transposition table |
| `search` | ID α–β, qsearch, ordering heuristics |
| `book` | Early-game UCI line book |
| `uci` | Protocol + async search control |
| `nets/` | int16 weight blobs |
| `tests/` | Elo / tactics measurement |

## Neural evaluation (NNUE)

NetMate’s default leaf scorer is an **Efficiently Updatable Neural Network–class** value net (Chess768 feature set):

| Stage | Detail |
|-------|--------|
| **Input** | 768 binary features = 12 piece types × 64 squares (piece–square encoding) |
| **Perspectives** | Separate accumulators for White- and Black-oriented views (board flip + color swap) |
| **Hidden** | Width **128** per perspective; **SCReLU** = square(clip(x, 0, QA)) |
| **Head** | Concatenate **side-to-move ∥ non-side-to-move** → linear → centipawns |
| **Quantization** | Layer-0 × QA (255), layer-1 × QB (64); runtime dequant `SCALE/(QA²·QB)` with SCALE=400 |
| **Runtime** | Pure C++ int16/int32 matmuls — no Torch/CUDA in the engine binary |

Search consumes **side-to-move–relative** scores; `evaluate()` exposes **white-relative** cp for UCI/`eval`.

Default weights are an MIT Chess768 checkpoint (Tuna); see `NOTICE.md`. NetMate implements loading, feature indexing, activation, and search integration. `tools/train_nnue.py` / `finetune_nnue.py` are optional PyTorch experiment entry points (labeling via Stockfish, export back to the same quantized blob layout).

## Handcrafted fallback (HCE)

If `UseNNUE` is off or weights fail to load, eval falls back to **PeSTO** tapered material + PST, plus mobility, pawn structure, king safety, and threat terms — useful for debugging and ablations.

## Search

1. Opening book probe (early ply only).
2. **Iterative deepening** with aspiration windows (depth ≥ 5).
3. Per node: TT probe → static eval → guarded RFP / null-move → generate & order → LMR / re-search → TT store.
4. **Quiescence**: stand-pat, captures/promotions, SEE pruning, near-tip quiet checks.
5. Root soft scores discourage hanging material without brittle hard move-list filters.

Ordering stack: TT move → good captures (MVV-LVA, SEE, checking captures) → killers → countermove / history → remaining quiets.

## Evaluation contract

```cpp
// White-relative centipawns from evaluate(pos)
int evaluate_stm(const Position& pos) {
    const int score = evaluate(pos);
    return pos.side_to_move() == WHITE ? score : -score;
}
```

## Concurrency

- UCI `go` runs on a **background thread**; `stop`/`quit` trip an atomic cancel flag.
- Match harnesses use **multi-process** parallelism (one NetMate + one Stockfish per game worker), not lazy-SMP inside a single NetMate process.

## Performance notes

Leaf eval dominates node cost once move gen is solid. NNUE keeps inference in-process and quantized so short time controls (300–500 ms/move) still reach useful depths. Aggressive root move filtering and per-node `make`/`unmake` for check detection were measured to collapse NPS — see search history in the repo evolution.
