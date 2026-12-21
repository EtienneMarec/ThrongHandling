# Step 6: local avoidance on fixed scenes

Run on a busy machine or on battery: the cost is left out. The other columns depend on the seed only.

Machine: 13th Gen Intel(R) Core(TM) i7-13650HX, commit fcb61ca, 2026-12-21T23:15:21. Medians over 5 seeds (worst seed for the deepest overlap); at most 120 s simulated.

## Checks

| Check | Result | Detail |
|---|---|---|
| every scene run twice (metrics, then timed): same final fingerprint | PASS | `20 runs, checked by --scene-report` |
| agents start apart and on open ground, never enter a wall; metrics checked on hand-made positions (ctest: test_avoid) | PASS | `run by the build step (ctest)` |

## Scenes

| Scene | Method | Agents | Finished | Travel time / shortest (p50, p95) | Overlaps per agent per tick | Overlap depth p99 | Deepest | Door flow | Agents stuck at least once | ns per agent per tick |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| crossing | separation | 400 | 100.0 % | 1.30, 1.66 | 0.0481 | 36.2 cm | 49.3 cm | – | 0.8 % | – |
| door | separation | 300 | 99.0 % | 2.51, 7.28 | 0.4093 | 48.6 cm | 50.0 cm | 3.02 /s | 31.3 % | – |
| door-both-ways | separation | 300 | 95.7 % | 2.93, 8.21 | 0.2288 | 47.8 cm | 50.0 cm | 2.79 /s | 38.7 % | – |
| circle | separation | 200 | 100.0 % | 1.43, 1.63 | 0.0001 | 6.9 cm | 15.2 cm | – | 0.0 % | – |

Agents are disks of radius 0.25 m: two of them overlap below 0.5 m, and an overlap 50 cm deep means the same point. Depth p99 is over the overlapping pairs of every tick. Stuck: less than 1 m in 5 s, which also counts agents that queue at the door.
