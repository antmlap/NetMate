# Testing NetMate

This guide covers every first-party check in the repository: build sanity, tactics, evaluation calibration, and rated matches against Stockfish.

## Prerequisites

```bash
make engine                 # produces ./netmate
```

| Check | Needs |
|-------|--------|
| Perft stub | compiler only |
| Tactics suite | `./netmate` |
| Eval compare / SF matches | Stockfish binary |
| NNUE train scripts | Python venv + `torch`, `chess` (optional) |

Stockfish is resolved as `/usr/local/bin/stockfish` (Homebrew) or `stockfish` on `PATH`. Install via your package manager if missing.

Python scripts use the stdlib only for tactics/matches (`bench_tactics.py`, `match_sf.py`, `compare_eval.py`). Diagnostic scripts that import `chess` need:

```bash
python3 -m venv .venv
.venv/bin/pip install chess
# optional training:
.venv/bin/pip install torch numpy
```

---

## One-command smoke test

```bash
make test
```

Builds the engine (if needed) and runs the tactics gate at 500 ms. Exit code `0` means pass (≥18/20 by default policy in the script; current builds aim for **20/20**).

---

## 1. Move generation (perft stub)

```bash
make stub
./perft_stub
```

Confirms attack tables and legality plumbing compile and run. Use this after touching `board.cpp` / `movegen.cpp`.

---

## 2. Tactics strength gate

Curated mates and winning tactics. The engine must play an accepted best move within the time budget.

```bash
python3 tests/bench_tactics.py --movetime 500 --workers 8 --hash 128
```

| Flag | Default | Notes |
|------|---------|--------|
| `--movetime` | 500 | ms per position |
| `--workers` | ≤8 | parallel engines (RAM ≈ workers × hash) |
| `--hash` | 128 | MB TT per worker |

**Pass criterion:** high hit rate (project gate prints `PASS` around ~2000-class tactics; expect **≥18/20**, typically **20/20**).

Suite source: `tests/bench_tactics.py` (`SUITE` list) and optional `tests/tactics.epd`.

Example output:

```
OK   Mate1a           got=e1e8     want=e1e8
…
Score: 20/20 (100.0%) @ 500ms (8 workers)
Strength gate: PASS (≈2000-class tactics)
```

---

## 3. Static eval vs Stockfish

Compares NetMate `eval` (white-relative cp) to Stockfish search scores on diagnostic FENs. Useful after eval/NNUE changes.

```bash
python3 tests/compare_eval.py
python3 tests/compare_eval.py --sf-depth 12
```

The script keeps a single Stockfish process alive (piping `quit` too early aborts SF search). Mate positions are skipped for the numeric delta gate.

Manual check:

```
./netmate
position fen <FEN>
eval
```

Look for `info string eval cp … nnue` or `… hce`.

---

## 4. Matches vs Stockfish

Parallel game runner: `tests/match_sf.py`.

### UCI Elo (preferred rating target)

```bash
# Club 2000 — primary open-source strength check
python3 tests/match_sf.py --games 24 --movetime 400 --elo 2000 --workers 6 --hash 256

# Slightly more time
python3 tests/match_sf.py --games 24 --movetime 500 --elo 2000 --workers 6 --hash 256

# Harder opponent
python3 tests/match_sf.py --games 12 --movetime 400 --elo 2200 --workers 6 --hash 256
```

When `--elo` is set, NetMate enables Stockfish `UCI_LimitStrength` + `UCI_Elo` only (Skill Level is **not** also set).

### Skill Level

```bash
python3 tests/match_sf.py --games 24 --movetime 400 --skill 5 --workers 6 --hash 256
```

Skill levels are **not** the same as UCI Elo; prefer `--elo` for published comparisons.

### Flags

| Flag | Meaning |
|------|---------|
| `--games` | Number of games (colors alternate) |
| `--movetime` | ms per move for both engines |
| `--elo` / `--skill` | SF strength limit |
| `--workers` | Parallel games (each game = 2 engines × hash) |
| `--hash` | TT MB **per engine process** |

**RAM tip:** `workers × 2 × hash` MB peak. Example: 6 × 2 × 256 ≈ **3 GB**.

### Interpreting results

```
NetMate vs SF@Elo2000: 14.0/24 (58.3%) @ 400ms/move
Taxonomy: blunder_material=6, ce_win=13, draw=2, …
```

- Score is points / games (win = 1, draw = ½).
- Taxonomy tags come from post-game heuristics (material swings, quick mates, long grind-outs).
- Variance is high below ~50 games; use 24+ for release claims.

### Suggested release checklist

| Step | Command | Expect |
|------|---------|--------|
| Tactics | `make test` | ≥18/20 (prefer 20/20) |
| Elo 2000 | `match_sf.py … --elo 2000 --games 24` | ≥50% at 400 ms |
| Optional | same @ 500 ms | stable or better |

---

## 5. Diagnostics (optional)

| Script | Purpose |
|--------|---------|
| `tests/diagnose_blunders.py` | Replay NetMate vs SF and sample material-blunder FENs |
| `tests/blunder_report.md` | Human notes from past sessions |

These require `python-chess` and Stockfish.

---

## 6. NNUE training tools (optional)

Not part of the default release gate. See `tools/`:

```bash
.venv/bin/python tools/train_nnue.py --help
.venv/bin/python tools/finetune_nnue.py --help
```

Default shipping net remains `nets/ce-chess768.bin` (Tuna MIT). Experimental outputs (`ce-trained.bin`, `ce-finetuned.bin`) are gitignored until validated.

To try another net:

```
setoption name EvalFile value nets/ce-chess768-t30.bin
setoption name UseNNUE value true
```

---

## Continuous integration ideas

A minimal CI job can:

1. `make PORTABLE=1 engine`
2. `python3 tests/bench_tactics.py --movetime 200 --workers 4 --hash 64`

Skip Stockfish matches in CI unless SF is installed in the image (matches are slow and CPU-heavy).

---

## Troubleshooting

| Symptom | Likely cause |
|---------|----------------|
| `missing engine binary: …/netmate` | Run `make engine` from repo root |
| `SF unavailable` / timeouts | Install Stockfish; avoid closing stdin before `bestmove` |
| Eval says `hce` | NNUE file not found — cwd must see `nets/ce-chess768.bin`, or set `EvalFile` |
| OOM / machine thrash | Lower `--workers` or `--hash` |
| Weak play suddenly | Confirm `UseNNUE true` and net path; check `eval` prints `nnue` |
