# Track C5: what passers-by cost

Commit a7aa7a1, 2026-12-23T06:55:26, 13th Gen Intel(R) Core(TM) i7-13650HX, CPU load before measuring 6.0 %. 0.05 people per m2, 100 places, ORCA for everybody, no levels of detail, seed 1, 3,600 ticks after 18,000, median of 3 run(s). Knowing where to go runs on one thread, within 20,000 cells searched per tick; walking runs on all of them.

| People | Threads | Version | Knowing where to go, median | p99 | Whole tick, median | p99 | Longest | Waiting for a path | Fits in 4 ms |
|---:|---:|---|---:|---:|---:|---:|---:|---:|---|
| 10,000 | 6 | astar | 0.374 ms | 3.46 ms | 1.60 ms | 4.75 ms | 5.18 ms | 1 | no |
| 10,000 | 6 | groups | 0.064 ms | 3.46 ms | 1.45 ms | 4.89 ms | 5.28 ms | 0 | no |
| 10,000 | 6 | followers | 0.202 ms | 3.44 ms | 1.52 ms | 4.79 ms | 5.23 ms | 0 | no |
| 10,000 | 6 | streets | 0.062 ms | 0.07 ms | 1.22 ms | 1.45 ms | 2.02 ms | 0 | yes |
| 10,000 | 6 | fields | 0.055 ms | 0.06 ms | 1.27 ms | 1.53 ms | 2.04 ms | 0 | yes |
| 10,000 | 6 | cache | 0.068 ms | 3.41 ms | 1.40 ms | 4.79 ms | 5.22 ms | 0 | no |
| 10,000 | 6 | hops | 0.060 ms | 0.07 ms | 1.42 ms | 1.74 ms | 2.24 ms | 0 | yes |
| 10,000 | 6 | mixed | 0.070 ms | 3.48 ms | 1.57 ms | 5.01 ms | 5.43 ms | 0 | no |
| 5,000 | 1 | astar | 0.011 ms | 2.66 ms | 2.15 ms | 4.82 ms | 5.69 ms | 0 | no |
| 5,000 | 1 | groups | 0.026 ms | 2.22 ms | 2.38 ms | 4.65 ms | 5.65 ms | 0 | no |
| 5,000 | 1 | followers | 0.016 ms | 2.43 ms | 2.11 ms | 4.58 ms | 6.79 ms | 0 | no |
| 5,000 | 1 | streets | 0.010 ms | 0.02 ms | 2.00 ms | 2.20 ms | 4.52 ms | 0 | yes |
| 5,000 | 1 | fields | 0.010 ms | 0.02 ms | 1.73 ms | 1.98 ms | 5.43 ms | 0 | yes |
| 5,000 | 1 | cache | 0.011 ms | 1.38 ms | 2.05 ms | 3.58 ms | 5.20 ms | 0 | yes |
| 5,000 | 1 | hops | 0.010 ms | 0.02 ms | 2.32 ms | 2.60 ms | 5.11 ms | 0 | yes |
| 5,000 | 1 | mixed | 0.026 ms | 1.35 ms | 2.26 ms | 3.66 ms | 5.09 ms | 0 | yes |
| 20,000 | 6 | astar | 3.109 ms | 3.64 ms | 5.81 ms | 6.57 ms | 7.29 ms | 6 | no |
| 20,000 | 6 | fields | 0.098 ms | 0.12 ms | 2.69 ms | 3.00 ms | 3.87 ms | 0 | yes |
| 20,000 | 6 | cache | 0.107 ms | 3.62 ms | 3.00 ms | 6.58 ms | 7.23 ms | 0 | no |
| 20,000 | 6 | mixed | 0.130 ms | 3.71 ms | 3.42 ms | 7.07 ms | 7.78 ms | 0 | no |
| 40,000 | 6 | astar | 3.593 ms | 4.22 ms | 9.49 ms | 10.74 ms | 12.00 ms | 3,899 | no |
| 40,000 | 6 | fields | 0.163 ms | 0.22 ms | 5.67 ms | 6.41 ms | 7.30 ms | 0 | no |
| 40,000 | 6 | cache | 0.189 ms | 4.14 ms | 6.43 ms | 10.65 ms | 11.99 ms | 1 | no |
| 40,000 | 6 | mixed | 0.277 ms | 4.28 ms | 7.16 ms | 11.21 ms | 12.28 ms | 6 | no |

Same final state in every run: PASS. Fits: whole tick under 4 ms at p99.
