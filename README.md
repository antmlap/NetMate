# NetMate

**NetMate** is a **C++17** chess engine that scores positions with a **quantized neural network** inside a high-performance search loop. Built end-to-end for systems and ML-adjacent work: bitboards, adversarial search, on-CPU neural inference, and automated strength testing against Stockfish.

| | |
|---|---|
| **Language** | C++17 (native binary, no Python in the hot path) |
| **ML** | Quantized neural network position evaluator (int16 weights, CPU inference) |
| **Search** | Alpha-beta game-tree search with caching, pruning, and quiescence |
| **Protocol** | UCI (works with standard chess GUIs) |
| **Measured** | **~58–60%** vs Stockfish **Elo 2000** @ 400–500 ms/move · tactics **20/20** |
| **License** | [MIT](LICENSE) |

```bash
make engine && ./netmate
```

---

## Engineering highlights

- **Neural network in production C++** — Custom CPU inference for a small feed-forward net that scores every leaf of the search tree (thousands–millions of evaluations per second). Weights are **int16-quantized**; no GPU or Python runtime in the engine binary.
- **Performance-critical systems** — Bitboard board state, async UCI search with cancel, transposition-table caching, and careful move ordering so short time controls still reach useful depth.
- **Classical algorithms + ML** — Alpha-beta / minimax-family search with pruning and extensions, combined with learned evaluation instead of hand-tuned heuristics alone.
- **Measurement & tooling** — Parallel match harness vs Stockfish Elo limits, tactics regression suite, UCI protocol surface, and a localhost web UI to play the engine.

Default network weights ship from an MIT-licensed Chess768 / NNUE checkpoint (see [NOTICE.md](NOTICE.md)); NetMate owns the **C++ inference path**, search integration, and measurement pipeline. Optional PyTorch scripts under `tools/` support further training / fine-tuning experiments.

---

## Features

- Bitboard position state, Zobrist hashing, legal move generation, SEE
- Iterative deepening α–β with PVS-style late moves, TT, aspiration
- Null-move pruning, reverse futility, LMR, selective extensions
- Quiescence (captures, promotions, shallow quiet checks)
- Killers, history, countermove, capture-history ordering
- Compact opening book
- **NNUE** Chess768 inference (`UseNNUE` / `EvalFile`) with PeSTO handcrafted fallback
- Parallel Python strength gates (tactics suite, Stockfish Elo/skill matches)
- Localhost web play (`make web`)

---

## Quick start

### Requirements

- C++17 compiler (`clang++` or `g++`), `make`, pthread
- Strength tests: [Stockfish](https://stockfishchess.org/) on `PATH` or `/usr/local/bin/stockfish`
- Web UI / training extras: `python3 -m venv .venv && .venv/bin/pip install -r requirements.txt` (`torch` optional for training)

### Build

```bash
make engine              # → ./netmate  (-O3 -DNDEBUG -march=native)
make PORTABLE=1 engine   # portable (-O2, no -march=native)
make stub                # → ./perft_stub
make test                # build + tactics gate
make web                 # localhost play UI → http://127.0.0.1:8765
```

### Run (UCI)

```bash
./netmate
```

```
uci
isready
ucinewgame
position startpos
go movetime 1000
```

Point any UCI GUI at `./netmate`. Keep `nets/ce-chess768.bin` discoverable from the working directory, or set `EvalFile` to an absolute path.

### Play in the browser

```bash
make web
# open http://127.0.0.1:8765
```

### UCI options

| Option | Default | Meaning |
|--------|---------|---------|
| `Hash` | 64 MB | Transposition table (1–16384 MB) |
| `UseNNUE` | `true` | Neural leaf eval when weights load |
| `EvalFile` | `nets/ce-chess768.bin` | Quantized Chess768 weight file |

Helpers: `eval` / `d` → static score tagged `nnue` or `hce`.

---

## Documentation

| Doc | Contents |
|-----|----------|
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | NNUE + search architecture |
| [docs/TESTING.md](docs/TESTING.md) | Tactics, Elo matches, CI tips |
| [NOTICE.md](NOTICE.md) | Model / data attribution |
| [CONTRIBUTING.md](CONTRIBUTING.md) | Contribution guidelines |
| [LICENSE](LICENSE) | MIT |

---

## Evaluation (reproducible)

Harness: 6 parallel games, 256 MB hash per engine process:

| Opponent | Time control | Score |
|----------|--------------|-------|
| Stockfish UCI Elo **2000** | 400 ms/move | **~58%** (14.0/24) |
| Stockfish UCI Elo **2000** | 500 ms/move | **~60%** (14.5/24) |
| Internal tactics suite | 500 ms/position | **20/20** |

```bash
python3 tests/bench_tactics.py --movetime 500 --workers 8 --hash 128
python3 tests/match_sf.py --games 24 --movetime 400 --elo 2000 --workers 6 --hash 256
```

Results depend on CPU, Stockfish build, and variance; treat published figures as a calibrated baseline.

---

## Resume / portfolio blurb

Built **NetMate**, a C++ chess engine that evaluates positions with a **quantized neural network** inside a high-performance game-tree search. Combined classical algorithms (alpha-beta search, caching, pruning) with on-CPU neural network inference, and validated strength with automated matches against Stockfish (~58–60% at Elo 2000, 400–500 ms/move) plus a tactics regression suite.

---

## Layout

```
include/   Board, movegen, search, NNUE, UCI APIs
src/       Implementation
nets/      Quantized network weights (attribution in NOTICE.md)
tests/     Strength & regression harnesses
tools/     Optional NNUE train / fine-tune experiments
web/       Localhost play UI
docs/      Architecture & testing
```

---

## License

MIT — [LICENSE](LICENSE). Third-party model and table attribution: [NOTICE.md](NOTICE.md).
