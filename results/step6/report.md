# Step 6: local avoidance on fixed scenes

Run on a busy machine or on battery: the cost is left out. The other columns depend on the seed only.

Machine: 13th Gen Intel(R) Core(TM) i7-13650HX, commit 2cf9f6a, 2026-12-21T23:40:37. Medians over 5 seeds (worst seed for the deepest overlap); at most 120 s simulated.

## Checks

| Check | Result | Detail |
|---|---|---|
| every scene run twice (metrics, then timed): same final fingerprint | PASS | `60 runs, checked by --scene-report` |
| agents start apart and on open ground, never enter a wall; metrics checked on hand-made positions (ctest: test_avoid) | PASS | `run by the build step (ctest)` |

## Scenes

| Scene | Method | Agents | Finished | Travel time / shortest (p50, p95) | Overlaps per agent per tick | Overlap depth p99 | Deepest | Door flow | Agents stuck at least once | Mean acceleration | ns per agent per tick |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| crossing | separation | 400 | 100.0 % | 1.30, 1.66 | 0.0481 | 36.2 cm | 49.3 cm | – | 0.8 % | 0.81 m/s² | – |
| crossing | ORCA | 400 | 100.0 % | 1.16, 1.81 | 0.1618 | 0.6 cm | 16.5 cm | – | 11.0 % | 0.36 m/s² | – |
| crossing | RVO | 400 | 100.0 % | 2.58, 4.01 | 0.0380 | 19.3 cm | 31.8 cm | – | 83.0 % | 0.50 m/s² | – |
| door | separation | 300 | 99.0 % | 2.51, 7.28 | 0.4093 | 48.6 cm | 50.0 cm | 3.02 /s | 31.3 % | 1.18 m/s² | – |
| door | ORCA | 300 | 100.0 % | 2.29, 4.58 | 0.5005 | 0.7 cm | 16.2 cm | 5.43 /s | 45.7 % | 0.44 m/s² | – |
| door | RVO | 300 | 100.0 % | 3.12, 6.99 | 0.0461 | 17.6 cm | 30.0 cm | 3.26 /s | 74.3 % | 0.55 m/s² | – |
| door-both-ways | separation | 300 | 95.7 % | 2.93, 8.21 | 0.2288 | 47.8 cm | 50.0 cm | 2.79 /s | 38.7 % | 1.14 m/s² | – |
| door-both-ways | ORCA | 300 | 53.0 % | 5.58, 10.24 | 0.6978 | 0.3 cm | 10.8 cm | 1.70 /s | 92.0 % | 0.34 m/s² | – |
| door-both-ways | RVO | 300 | 1.3 % | 2.55, 3.74 | 0.0057 | 14.6 cm | 21.7 cm | 0.21 /s | 99.3 % | 0.43 m/s² | – |
| circle | separation | 200 | 100.0 % | 1.43, 1.63 | 0.0001 | 6.9 cm | 15.2 cm | – | 0.0 % | 0.71 m/s² | – |
| circle | ORCA | 200 | 100.0 % | 1.56, 1.82 | 0.3170 | 1.9 cm | 36.9 cm | – | 41.5 % | 0.36 m/s² | – |
| circle | RVO | 200 | 100.0 % | 1.72, 1.99 | 0.0684 | 27.9 cm | 41.4 cm | – | 44.0 % | 0.65 m/s² | – |

Agents are disks of radius 0.25 m: two of them overlap below 0.5 m, and an overlap 50 cm deep means the same point. Depth p99 is over the overlapping pairs of every tick. Stuck: less than 1 m in 5 s, which also counts agents that queue at the door. Mean acceleration: how much agents keep changing their velocity.

## Criteria

Fixed before measuring, on the worst seed. A method that fails one is reported as such, not tuned until it passes.

| Method | Criterion | Result | Measured |
|---|---|---|---|
| ORCA | overlap depth p99 under 5 cm in every scene | PASS | crossing 2.2 cm, door 1.3 cm, door-both-ways 0.3 cm, circle 4.1 cm |
| ORCA | 95 % finished in 120 s: crossing, door one way, circle | PASS | crossing 100.0 %, door 100.0 %, circle 100.0 % |
| ORCA | door both ways: at most half as many stuck agents as separation (median) | FAIL | 92.0 % against 38.7 % |
| RVO | overlap depth p99 under 5 cm in every scene | FAIL | crossing 20.9 cm, door 20.0 cm, door-both-ways 17.4 cm, circle 33.3 cm |
| RVO | 95 % finished in 120 s: crossing, door one way, circle | FAIL | crossing 86.5 %, door 99.3 %, circle 100.0 % |
| RVO | door both ways: at most half as many stuck agents as separation (median) | FAIL | 99.3 % against 38.7 % |
