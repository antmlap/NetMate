# Third-party notices

NetMate is MIT-licensed. It incorporates or builds on the following open work:

## PeSTO evaluation tables

Middlegame/endgame material values and piece-square tables used in the
hand-crafted evaluator (`src/eval.cpp`) come from **PeSTO**, as published on the
[Chess Programming Wiki](https://www.chessprogramming.org/PeSTO%27s_Evaluation_Function).
These tables are treated as public-domain / freely reusable classical data.

## Tuna NNUE (MIT)

Default neural network weights:

- File: `nets/ce-chess768.bin`
- Origin: `tuna-100/quantised.bin` from [Andrew-Y-Xia/Tuna](https://github.com/Andrew-Y-Xia/Tuna)
- License: MIT
- Architecture: Chess768 dual-perspective `(768 → 128) × 2 → 1` with SCReLU

Inference and the on-disk quantized layout in `src/nnue.cpp` follow Tuna’s MIT
NNUE design. See also `nets/ATTRIBUTION.md`.

Optional alternate checkpoint `nets/ce-chess768-t30.bin` is from the same
Tuna `pre3` series (MIT).

## Ideas and references (not copied code)

Search and evaluation *ideas* common in the engine-programming community
(LMR, null-move, countermove history, SEE, etc.) are documented on the
[Chess Programming Wiki](https://www.chessprogramming.org/). Architecture was
also informed by reading MIT-licensed engines such as Tuna and Infiniti;
NetMate’s implementation is original C++ in this repository.

## Test dependencies

Python match/tactics scripts may use [python-chess](https://github.com/niklasf/python-chess)
(GPL-compatible for many uses; check its license for your distribution model)
and a local [Stockfish](https://stockfishchess.org/) binary for strength tests.
Stockfish itself is **not** distributed with NetMate.
