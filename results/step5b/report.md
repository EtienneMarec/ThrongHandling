# Step 5b: the city on the simd arrays and the job system

Machine: 13th Gen Intel(R) Core(TM) i7-13650HX, 20 logical CPUs, AC power: True, CPU load before measuring: 8.6%, power mode on AC: best performance, commit 751a7f8, 2026-12-22T00:51:48.

## Checks

| Check | Result | Detail |
|---|---|---|
| compare mode, city-astar-simd on 6 threads vs city-astar, 3000 agents, every tick, field by field | PASS | `IDENTICAL city-astar-simd vs city-astar over 900 ticks, fingerprint=8f573308ec89e375` |
| compare mode, city-hpa-simd on 6 threads vs city-hpa, 3000 agents, every tick, field by field | PASS | `IDENTICAL city-hpa-simd vs city-hpa over 900 ticks, fingerprint=cc8ba776357ae4bb` |
| compare mode, city-flow-simd on 6 threads vs city-flow, 3000 agents, every tick, field by field | PASS | `IDENTICAL city-flow-simd vs city-flow over 900 ticks, fingerprint=7f854cbe510eef1a` |
| sweep: same final fingerprint in every run and on 1 and 6 threads | PASS | `16 configurations` |

## Agents in the budget

10 destinations, path budget 20,000 work units per tick (path work is part of the tick and runs on one thread). Interpolated crossing: log-log, as in step 4.

| Method | Threads | Largest measured under budget | Interpolated crossing |
|---|---:|---:|---:|
| HPA* | 1 | 10,000 | 13,914 |
| HPA* | 6 | 40,000 | above every point |
| flow field | 1 | 20,000 | 42,841 |
| flow field | 6 | 100,000 | 173,345 |

## Tick times

| Method | Threads | Agents | Median tick | p99 tick | ns per agent | Path work per tick | Backlog |
|---|---:|---:|---:|---:|---:|---:|---:|
| HPA* | 1 | 5,000 | 0.80 ms | 1.04 ms | 159.1 | 368 | 0 |
| HPA* | 1 | 10,000 | 2.15 ms | 2.48 ms | 215.4 | 743 | 0 |
| HPA* | 1 | 20,000 | 5.23 ms | 6.75 ms | 261.3 | 1,809 | 0 |
| HPA* | 1 | 40,000 | 12.39 ms | 16.98 ms | 309.8 | 4,271 | 0 |
| HPA* | 6 | 5,000 | 0.19 ms | 0.35 ms | 37.5 | 368 | 0 |
| HPA* | 6 | 10,000 | 0.45 ms | 0.73 ms | 45.4 | 743 | 0 |
| HPA* | 6 | 20,000 | 1.14 ms | 1.57 ms | 56.8 | 1,809 | 0 |
| HPA* | 6 | 40,000 | 2.81 ms | 3.59 ms | 70.3 | 4,271 | 0 |
| flow field | 1 | 20,000 | 1.35 ms | 1.72 ms | 67.5 | 0 | 0 |
| flow field | 1 | 50,000 | 3.78 ms | 4.74 ms | 75.7 | 0 | 0 |
| flow field | 1 | 100,000 | 8.86 ms | 10.98 ms | 88.6 | 0 | 0 |
| flow field | 1 | 200,000 | 21.11 ms | 25.59 ms | 105.6 | 0 | 0 |
| flow field | 6 | 20,000 | 0.27 ms | 0.39 ms | 13.7 | 0 | 0 |
| flow field | 6 | 50,000 | 0.75 ms | 0.97 ms | 15.1 | 0 | 0 |
| flow field | 6 | 100,000 | 1.73 ms | 2.11 ms | 17.3 | 0 | 0 |
| flow field | 6 | 200,000 | 4.08 ms | 4.72 ms | 20.4 | 0 | 0 |

A backlog above a few requests means the point is still in its cold start, or that the path budget is too small for that many agents: its tick time then includes a full path budget.
