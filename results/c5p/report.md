# Track C5: passers-by with a smaller budget of searches

Commit ad35ed9, 2026-12-23T09:48:38, 13th Gen Intel(R) Core(TM) i7-13650HX, CPU load before measuring 2.4 %. Same world as in [the first cost report](../c5c/report.md), but 2,500 cells searched per tick at most instead of 20,000; 3,600 ticks after 18,000, median of 3 run(s).

| People | Threads | Version | Knowing where to go, p99 | Whole tick, median | p99 | Longest | Wait for a path, median | p99 | Still waiting at the end | Fits in 4 ms |
|---:|---:|---|---:|---:|---:|---:|---:|---:|---:|---|
| 5,000 | 1 | astar | 0.49 ms | 2.47 ms | 2.77 ms | 3.95 ms | 0.05 s | 0.40 s | 0 | yes |
| 5,000 | 1 | cache | 0.41 ms | 2.08 ms | 2.56 ms | 4.09 ms | 0.02 s | 0.17 s | 0 | yes |
| 5,000 | 1 | mixed | 0.43 ms | 2.34 ms | 2.86 ms | 4.42 ms | 0.02 s | 0.10 s | 0 | yes |
| 10,000 | 6 | astar | 0.58 ms | 2.04 ms | 2.33 ms | 2.99 ms | 77.35 s | 95.35 s | 5,220 | yes |
| 10,000 | 6 | cache | 0.56 ms | 1.31 ms | 1.87 ms | 2.46 ms | 0.07 s | 0.33 s | 0 | yes |
| 10,000 | 6 | mixed | 0.58 ms | 1.61 ms | 2.11 ms | 2.79 ms | 0.07 s | 0.33 s | 0 | yes |
| 20,000 | 6 | astar | 0.76 ms | 3.72 ms | 4.28 ms | 4.90 ms | 329.67 s | 358.97 s | 10,063 | no |
| 20,000 | 6 | cache | 0.73 ms | 3.10 ms | 3.52 ms | 4.30 ms | 329.70 s | 359.00 s | 5,156 | yes |
| 20,000 | 6 | mixed | 0.75 ms | 3.84 ms | 4.32 ms | 4.86 ms | 3.72 s | 6.80 s | 166 | no |
| 40,000 | 6 | astar | 0.93 ms | 4.27 ms | 4.91 ms | 5.65 ms | 330.75 s | 359.30 s | 32,380 | no |
| 40,000 | 6 | cache | 0.94 ms | 4.19 ms | 4.75 ms | 5.80 ms | 330.75 s | 359.30 s | 31,493 | no |
| 40,000 | 6 | mixed | 1.10 ms | 5.51 ms | 6.38 ms | 7.95 ms | 331.25 s | 358.97 s | 12,357 | no |

Same final state in every run: PASS. Fits: whole tick under 4 ms at p99.
