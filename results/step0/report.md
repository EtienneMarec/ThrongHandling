# Step 0: bench pipeline (drift placeholder)

Machine: 13th Gen Intel(R) Core(TM) i7-13650HX, 20 logical CPUs, AC power: True, CPU load before measuring: 9.3%, bench pinned to CPUs 0xfff (performance cores), power mode on AC: best performance, commit c64769d, 2026-12-21T13:34:33.

## Determinism

| Check | Result | Detail |
|---|---|---|
| drift, 20000 agents, seed 1 run twice: fingerprint equal at every tick (1000 ticks) | PASS | `final d563fd947ae746bd / d563fd947ae746bd` |
| drift, 20000 agents, seed 1 vs seed 2: final fingerprints differ | PASS | `final d563fd947ae746bd / 19be29dcb76da616` |
| compare mode, drift vs drift, every tick, field by field | PASS | `IDENTICAL drift vs drift over 1000 ticks, fingerprint=d563fd947ae746bd` |
| sweep: same final fingerprint in every run of each agent count | PASS | `7 agent counts` |

## Budget

Largest measured agent count with p99 under 4 ms: 1024000. Interpolated crossing (log-log): 2,616,577 agents.

The drift placeholder does no AI work; it only validates the pipeline.
