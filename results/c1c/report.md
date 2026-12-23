# Track C1: 100,000 people, one village with bodies

Commit f0b39a6, 2026-12-23T04:43:29, 13th Gen Intel(R) Core(TM) i7-13650HX, CPU load before measuring 4.1 %. Ten villages of 10,000 people on a loop, 500 m apart, utility AI, 172,800 ticks from 6:00. The player goes around at 20 m/s, over the middle of every village. A village gets bodies at 150 m, loses them at 250 m; levels of detail of results/b1e around the player. Median of 3 runs; longest: over all of them. Memory: the most held by the process.

![Ticks](../figures/c1_world.png)

| | People | Threads | Tick, median | Tick, p99 | Longest tick | Tick of a change, median | Longest | Memory |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| ten villages, one with bodies | 100,000 | 6 | 0.18 ms | 0.54 ms | 1.77 ms | 0.48 ms | 1.77 ms | 138 MB |
| ten villages, one with bodies | 100,000 | 1 | 0.61 ms | 1.98 ms | 4.91 ms | 1.35 ms | 4.03 ms | 136 MB |
| ten villages, all with bodies | 100,000 | 6 | 1.24 ms | 2.43 ms | 4.65 ms |  |  | 151 MB |
| one village, with bodies | 10,000 | 6 | 0.11 ms | 0.33 ms | 1.71 ms |  |  | 24 MB |

Between two villages, when nobody has a body, a tick takes 0.10 ms (p99 0.22 ms).

| Criterion, fixed before the code | Result | Detail |
|---|---|---|
| same final state in every run, on 1 and 6 threads | PASS |  |
| 100,000 people: tick p99 of at most 4 ms on 6 threads | PASS | 0.54 ms |
| no tick above 4 ms when a village changes, in any run | PASS | 1.77 ms at worst, 164 changes per run |
