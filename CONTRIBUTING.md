# Contributing

Thanks for interest in NetMate. Small, focused changes are easiest to review.

## Ground rules

1. Keep the engine **MIT-clean** — do not paste GPL code (e.g. Stockfish sources) into the tree.
2. Prefer measurable changes: tactics suite and/or Elo matches before claiming strength gains.
3. Match existing style: C++17, anonymous namespaces for helpers, minimal comments.

## Workflow

```bash
git clone <repo-url> NetMate
cd NetMate
make engine
make test
```

Before opening a PR:

```bash
python3 tests/bench_tactics.py --movetime 500 --workers 8 --hash 128
# For search/eval changes, also:
python3 tests/match_sf.py --games 12 --movetime 400 --elo 2000 --workers 4 --hash 128
```

Document expected score deltas in the PR body (e.g. “tactics 20/20, Elo2000 12 games ≈55%”).

## Useful docs

- [docs/TESTING.md](docs/TESTING.md) — how to run every check
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — where to edit
- [NOTICE.md](NOTICE.md) — third-party obligations

## Neural network weights

Default net must remain attributed (Tuna MIT). New nets need a clear provenance note under `nets/` and an update to `NOTICE.md`.
