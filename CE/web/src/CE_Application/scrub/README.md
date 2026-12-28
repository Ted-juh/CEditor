# dragScrub

Pointer-drag value scrubbing. All interaction lives in the page; the program only
ever sees a normalised value.

```
dragScrub.ts         core — state machine + math, no DOM, no framework
dragScrubAction.ts   Svelte action — pointer capture, lock, wheel, keyboard
ScrubControl.svelte  widget — linear or rotary render, same core
```

## Use

Use `ScrubControl` with `value` / `onChange`.

## Measured behaviour

100 px of travel, sensitivity set so 200 px covers the full range:

| combine | right | up | up-right | up-left |
|---|---|---|---|---|
| `sum` | 0.500 | 0.500 | **0.707** | **0.000** |
| `projected` | 0.354 | 0.354 | 0.500 | 0.000 |
| `magnitude` | 0.500 | 0.500 | 0.500 | **-0.500** |

`sum` runs 1.41× on the diagonal and has a dead path where the opposing
diagonal cancels. `projected` never exceeds the pixels actually travelled — the
safe default — but pure-horizontal only counts for 71%; set `increaseAngle: 0`
if you want full horizontal rate with vertical contributing partially.
`magnitude` is the "nothing is wasted" option: same rate in every direction,
only the sign changes.
