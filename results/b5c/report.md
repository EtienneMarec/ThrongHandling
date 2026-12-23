# Track B5: what the trade of 100,000 people costs

Commit f0b39a6, 2026-12-23T04:43:24, 13th Gen Intel(R) Core(TM) i7-13650HX, CPU load before measuring 1.9 %. Ten villages of 10,000 people, 14,400 minutes after ten days, median of 3 run(s). A step is a minute of the village: it runs in one tick out of 120, the others cost nothing.

| Threads | Step, median | p99 | Longest |
|---:|---:|---:|---:|
| 1 | 0.018 ms | 0.069 ms | 0.202 ms |
| 6 | 0.008 ms | 0.022 ms | 0.181 ms |

| Criterion, fixed before the code | Result | Detail |
|---|---|---|
| same final state in every run, on 1 and 6 threads | PASS |  |
| 7. at most 0.4 ms at p99, on 1 and 6 threads | PASS | 0.069 ms |
