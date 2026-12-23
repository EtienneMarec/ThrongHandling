# Track B2: what it costs that 10,000 people look around

Commit 43a3b83, 2026-12-23T06:00:21, 13th Gen Intel(R) Core(TM) i7-13650HX, CPU load before measuring 3.2 %. 10,000 people with bodies, no levels of detail, seed 1, 7,200 ticks from noon, median of 3 run(s).

| Thieves | Order | Rays allowed | Threads | Looking, median | p99 | Longest | Whole tick, p99 |
|---:|---|---:|---:|---:|---:|---:|---:|
| 100 | deadline | 1000 | 6 | 0.240 ms | 0.359 ms | 1.478 ms | 2.17 ms |
| 100 | deadline | 1000 | 1 | 0.623 ms | 0.756 ms | 1.511 ms | 8.57 ms |
| 100 | everything | all | 6 | 0.236 ms | 0.372 ms | 1.324 ms | 2.04 ms |
| 100 | everything | all | 1 | 0.864 ms | 1.113 ms | 4.955 ms | 9.12 ms |
| 20 | deadline | 1000 | 6 | 0.111 ms | 0.196 ms | 0.651 ms | 1.96 ms |
| 500 | deadline | 1000 | 6 | 0.830 ms | 1.030 ms | 2.464 ms | 2.83 ms |
| 500 | everything | all | 6 | 0.913 ms | 1.142 ms | 5.993 ms | 2.95 ms |

| Criterion, fixed before the code | Result | Detail |
|---|---|---|
| same final state in every run, on 1 and 6 threads | PASS |  |
| 6a. at most 0.4 ms at p99 on 6 threads | PASS | 0.359 ms |
| 6b. the whole tick under 4 ms at p99 | PASS | 2.17 ms |
