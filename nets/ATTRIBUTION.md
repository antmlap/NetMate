# NNUE networks

## Shipped

| File | Origin | License | Notes |
|------|--------|---------|-------|
| `ce-chess768.bin` | Tuna `tuna-100/quantised.bin` | MIT | **Default** EvalFile |
| `ce-chess768-t30.bin` | Tuna `tuna-30` checkpoint | MIT | Optional alternate |

Both are Chess768 `(768→128)×2→1` quantized int16 networks. Load format and inference follow [Tuna](https://github.com/Andrew-Y-Xia/Tuna) (MIT).

## Experimental (gitignored)

Training scripts may write `ce-trained.bin` / `ce-finetuned.bin`. Do not ship them as default until validated against `docs/TESTING.md` strength gates.

## Switching nets

```
setoption name EvalFile value nets/ce-chess768-t30.bin
setoption name UseNNUE value true
```
