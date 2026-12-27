# NetMate

**NetMate** is a **C++17** chess engine that scores positions with a **quantized neural network** inside a high-performance search loop. Built end-to-end for systems and ML-adjacent work: bitboards, adversarial search, on-CPU neural inference, and automated strength testing against Stockfish.

## Play in the browser

NetMate runs on your machine. On macOS or Linux, install Git, a C++17 compiler with pthread support, `make`, and Python 3 with `venv` and `pip`. The board loads scripts and piece images from the web.

```bash
git clone https://github.com/antmlap/NetMate.git
cd NetMate
python3 -m venv .venv
.venv/bin/python -m pip install -r requirements.txt
make web
```

Open [http://127.0.0.1:8765](http://127.0.0.1:8765) and drag a white piece to make the first move. To play Black, choose **Black** under **You play** and click **New game**. Press `Ctrl+C` in the terminal to stop the server.

If port 8765 is busy, run `PORT=8766 make web` and open [http://127.0.0.1:8766](http://127.0.0.1:8766).

## Engine at a glance

| | |
|---|---|
| **Language** | C++17 (native binary, no Python in the hot path) |
| **ML** | Quantized neural network position evaluator (int16 weights, CPU inference) |
| **Search** | Alpha-beta game-tree search with caching, pruning, and quiescence |
| **Protocol** | UCI (works with standard chess GUIs) |
| **Measured** | **~58–60%** vs Stockfish **Elo 2000** @ 400–500 ms/move · tactics **19/20** with book disabled |
| **License** | [MIT](LICENSE) |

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

To start the engine directly from the repository root, run `make engine && ./netmate`.

### Requirements

- C++17 compiler (`clang++` or `g++`), `make`, pthread
- Strength tests: [Stockfish](https://stockfishchess.org/) on `PATH` or `/usr/local/bin/stockfish`
- For the [local board](#play-in-the-browser), install the Python dependencies above. Training experiments also require PyTorch.

### Build

```bash
make engine              # → ./netmate  (-O3 -DNDEBUG -march=native)
make PORTABLE=1 engine   # portable (-O2, no -march=native)
make stub                # → ./perft_stub
make test                # build + perft, opening-book control and tactics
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

### UCI options

| Option | Default | Meaning |
|--------|---------|---------|
| `Hash` | 64 MB | Transposition table (1–16384 MB) |
| `OwnBook` | `true` | Use the built-in opening book when available |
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

The Stockfish runs used six parallel games and 256 MB of hash per engine process. The tactics check used two workers and 128 MB per worker.

| Opponent | Time control | Score |
|----------|--------------|-------|
| Stockfish UCI Elo **2000** | 400 ms/move | **~58%** (14.0/24) |
| Stockfish UCI Elo **2000** | 500 ms/move | **~60%** (14.5/24) |
| Tactics, opening book disabled | 500 ms/position | **19/20** |
| Tactics, opening book enabled | 500 ms/position | **20/20** |

The opening book supplied three moves without search. The default tactics check disables it and counts a timeout before completing depth one as a miss. Add `--with-book` to reproduce the original setup.

```bash
python3 tests/bench_tactics.py --movetime 500 --workers 2 --hash 128
python3 tests/match_sf.py --games 24 --movetime 400 --elo 2000 --workers 6 --hash 256
```

Results depend on CPU, Stockfish build, and variance; treat published figures as a calibrated baseline.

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
