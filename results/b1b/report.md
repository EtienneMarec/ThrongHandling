# Track B1b: walking to one of 10,000 objects at rush hour

10,000 inhabitants, 200 m, 5 seeds, everyone leaves at a random moment of 120 minutes of the village (4 minutes of real time). Counts, not times: valid on a busy machine. Commit 5f5a568, 2026-12-22T11:14:51.

| Rush hour | Arrived, worst seed | Last arrival, minute | Blocked, worst seed | Squeezing | Trip, median / p99, minutes | Most people walking |
|---|---:|---:|---:|---:|---:|---:|
| everyone to work | 10,000 | 206 | 1.0% | 0.8% | 40 / 78 | 3,981 |
| half to work, half to bed | 10,000 | 234 | 3.1% | 2.5% | 48 / 104 | 5,287 |

| Criterion, fixed before the runs | Result | Detail |
|---|---|---|
| same final state on 2, 4 and 6 threads (seed 1, half to work, half to bed) | PASS |  |
| everyone to work: everyone arrives by minute 270 | PASS | 10,000 of 10,000 |
| everyone to work: less than 5% of the walking time blocked | PASS | 1.0% on the worst seed |
| half to work, half to bed: everyone arrives by minute 270 | PASS | 10,000 of 10,000 |
| half to work, half to bed: less than 5% of the walking time blocked | PASS | 3.1% on the worst seed |

Blocked: less than 1 m in 5 s. Squeezing: the 4 s that follow, when a stuck walker does not look at the others.
