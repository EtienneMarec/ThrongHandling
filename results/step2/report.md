# Step 2: uniform grid (same objects as step 1, grid neighbor search)

Machine: 13th Gen Intel(R) Core(TM) i7-13650HX, 20 logical CPUs, AC power: True, CPU load before measuring: 9.3%, bench pinned to CPUs 0xfff (performance cores), power mode on AC: best performance, commit c64769d, 2026-12-21T13:34:33.

## Determinism

| Check | Result | Detail |
|---|---|---|
| compare mode, grid vs naive, 2000 agents, every tick, field by field (1000 ticks) | PASS | `IDENTICAL grid vs naive over 1000 ticks, fingerprint=5d41acc5006de07f` |
| grid, 20000 agents, seed 1 run twice: fingerprint equal at every tick (600 ticks) | PASS | `final ec4fefd0ceebcade / ec4fefd0ceebcade` |
| grid, 20000 agents, seed 1 vs seed 2: final fingerprints differ | PASS | `final ec4fefd0ceebcade / 6556daf54f4ec31b` |
| compare mode, grid vs grid, every tick, field by field | PASS | `IDENTICAL grid vs grid over 600 ticks, fingerprint=ec4fefd0ceebcade` |
| sweep: same final fingerprint in every run of each agent count | PASS | `6 agent counts` |

## Budget

Largest measured agent count with p99 under 4 ms: 16000. Interpolated crossing (log-log): 20,223 agents.

Measured ticks per run: 600 up to 64,000 agents, then falling as 1/n (at least 60); the per-run tick count is in summary.csv.
The grid is rebuilt every tick by a counting sort (inside the timed step). Cells are at least the 2 m separation radius wide; each agent tests the agents of the 3×3 cells around it (about 10 per tick at 0.25 agents/m², against n for the naive version), then sorts the kept terms by id so that the sum is bit-identical to the naive one.
