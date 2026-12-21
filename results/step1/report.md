# Step 1: naive version (virtual update, O(n²) neighbors)

Machine: 13th Gen Intel(R) Core(TM) i7-13650HX, 20 logical CPUs, AC power: True, CPU load before measuring: 9.3%, bench pinned to CPUs 0xfff (performance cores), power mode on AC: best performance, commit c64769d, 2026-12-21T13:34:33.

## Determinism

| Check | Result | Detail |
|---|---|---|
| naive, 2000 agents, seed 1 run twice: fingerprint equal at every tick (300 ticks) | PASS | `final fca7d932d3eab1d4 / fca7d932d3eab1d4` |
| naive, 2000 agents, seed 1 vs seed 2: final fingerprints differ | PASS | `final fca7d932d3eab1d4 / 28708558d5d49d50` |
| compare mode, naive vs naive, every tick, field by field | PASS | `IDENTICAL naive vs naive over 300 ticks, fingerprint=fca7d932d3eab1d4` |
| sweep: same final fingerprint in every run of each agent count | PASS | `8 agent counts` |

## Budget

Largest measured agent count with p99 under 4 ms: 800. Interpolated crossing (log-log): 1,575 agents.

Measured ticks per run: 600 up to 1600 agents, then falling as 1/n² (at least 20); the per-run tick count is in summary.csv. With few ticks per run, the p99 is close to the worst tick.
Separation radius 2 m, density 0.25 agents/m²: about 3 neighbors per agent, but the naive version tests all n.
