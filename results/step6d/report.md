# Step 6d: separation or ORCA in the city

Commit 8b269b9, 2026-12-22T00:23:47. Flow fields, 10 destinations, medians over 5 seeds, 60 s counted after 60 s. No time is measured here: these counts depend on the seed only. Same bits as the scalar version for 1, 2 and 6 threads: checked by ctest (test_city_sim).

| Agents | Agents per m² | Method | Given up per agent per min (worst seed) | of which near a door | Arrivals per agent per min (worst seed) |
|---:|---:|---|---:|---:|---:|
| 20,000 | 0.25 | separation | 0.295 (0.298) | 0.125 | 0.109 (0.107) |
| 20,000 | 0.25 | ORCA | 0.978 (1.095) | 0.236 | 0.148 (0.141) |
| 5,000 | 0.25 | separation | 0.256 (0.315) | 0.127 | 0.404 (0.394) |
| 5,000 | 0.25 | ORCA | 1.472 (2.485) | 0.342 | 0.495 (0.326) |
| 5,000 | 0.1 | separation | 0.225 (0.277) | 0.121 | 0.257 (0.228) |
| 5,000 | 0.1 | ORCA | 0.084 (0.484) | 0.012 | 0.459 (0.418) |
| 5,000 | 0.05 | separation | 0.114 (0.152) | 0.046 | 0.190 (0.180) |
| 5,000 | 0.05 | ORCA | 0.019 (0.045) | 0.004 | 0.316 (0.315) |

Given up: less than 1 m of progress in 5 s, the agent draws another destination. Near a door: within 5 m of its middle.

## Criteria

Fixed before measuring, for 20,000 agents at 0.25 per m². The other rows were added after, to see where ORCA starts to jam.

| Criterion | Result | Measured |
|---|---|---|
| ORCA: at most half the routes given up with separation | FAIL | 0.978 against 0.295 |
| ORCA: at least as many arrivals | PASS | 0.148 against 0.109 |
| ORCA: at most half the routes given up near a door (otherwise the doors need a rule) | FAIL | 0.236 against 0.125 |
