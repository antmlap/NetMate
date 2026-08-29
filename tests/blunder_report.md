# NetMate material blunder samples (vs SF Skill 5 @ 200ms)

## Pattern
NetMate plays a "useful" quiet move while leaving an unprotected piece en prise. Search/eval is not treating "leave piece hanging" as catastrophic enough at short TC.

## Example 1 — abandon knight
- FEN before: `rnb1kb1r/pppp1ppp/5q2/4N3/4n3/2N5/PPPP1PPP/R1BQKB1R w KQkq - 2 5`
- NetMate played: `d1e2` (Qe2)
- After NetMate: Ne5 also hanging; Black took `e4c3` (Nxc3), material −3
- Diagnosis: quiet development while Nc3/Ne5 under fire

## Example 2 — ignore fork/pressure
- FEN before: `r1bq1rk1/pppp1ppp/2n2n2/b2Np3/1PB1P3/P4N2/2PP1PPP/R1BQK2R b KQ - 0 7`
- NetMate played: `f8e8` (Re8)
- SF took: `d5f6` (Nxf6+), material −3
- Diagnosis: rook shuffle instead of resolving Nd5 pressure on f6

## Example 3 — abandon bishop
- FEN before: `r1bqk1nr/pp2bppp/2pp4/nB2p3/4P3/2NP1N2/PPP2PPP/R1BQK2R w KQkq - 0 7`
- NetMate played: `d3d4`
- SF took: `c6b5` (cxb5), material −3
- Diagnosis: center push while Bb5 is hanging to the c6-pawn
