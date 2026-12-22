# Step 6d: separation, ORCA or both in the city

Commit a06ea1b, 2026-12-22T01:56:47. Flow fields, 10 destinations, medians over 5 seeds, 60 s counted after 60 s. These counts depend on the seed only. Same bits as the scalar version for 1, 2 and 6 threads: checked by ctest (test_city_sim).

| Agents | Agents per m² | Method | Given up per agent per min (worst seed) | of which near a door | Arrivals per agent per min (worst seed) | Overlaps per agent per tick | Overlap depth p99 |
|---:|---:|---|---:|---:|---:|---:|---:|
| 20,000 | 0.25 | separation | 0.295 (0.298) | 0.125 | 0.109 (0.107) | 0.071 | 40 cm |
| 20,000 | 0.25 | ORCA | 0.978 (1.095) | 0.236 | 0.148 (0.141) | 0.619 | 0 cm |
| 20,000 | 0.25 | mixed | 0.322 (0.366) | 0.098 | 0.157 (0.155) | 0.200 | 35 cm |
| 5,000 | 0.25 | separation | 0.256 (0.315) | 0.127 | 0.404 (0.394) | 0.068 | 43 cm |
| 5,000 | 0.25 | ORCA | 1.472 (2.485) | 0.342 | 0.495 (0.326) | 0.607 | 1 cm |
| 5,000 | 0.25 | mixed | 0.307 (0.390) | 0.125 | 0.562 (0.517) | 0.169 | 36 cm |
| 5,000 | 0.1 | separation | 0.225 (0.277) | 0.121 | 0.257 (0.228) | 0.017 | 37 cm |
| 5,000 | 0.1 | ORCA | 0.084 (0.484) | 0.012 | 0.459 (0.418) | 0.063 | 1 cm |
| 5,000 | 0.1 | mixed | 0.141 (0.243) | 0.029 | 0.403 (0.344) | 0.055 | 34 cm |
| 5,000 | 0.05 | separation | 0.114 (0.152) | 0.046 | 0.190 (0.180) | 0.006 | 35 cm |
| 5,000 | 0.05 | ORCA | 0.019 (0.045) | 0.004 | 0.316 (0.315) | 0.017 | 1 cm |
| 5,000 | 0.05 | mixed | 0.049 (0.099) | 0.011 | 0.299 (0.291) | 0.015 | 29 cm |

Given up: less than 1 m of progress in 5 s, the agent draws another destination. Near a door: within 5 m of its middle. Overlaps: neighbors closer than 0.5 m, sampled every second; 50 cm deep means the same point. Mixed: ORCA, but separation for an agent with 4 neighbors or more within 1 m.

## Cost

Not measured: the machine was busy or on battery.

## Criteria

Fixed before measuring, for 20,000 agents at 0.25 per m². The other rows were added after, to see where ORCA starts to jam.

| Method | Criterion | Result | Measured |
|---|---|---|---|
| ORCA | at most half the routes given up with separation | FAIL | 0.978 against 0.295 |
| ORCA | at least as many arrivals | PASS | 0.148 against 0.109 |
| ORCA | at most half the routes given up near a door (otherwise the doors need a rule) | FAIL | 0.236 against 0.125 |
| mixed | at most half the routes given up with separation | FAIL | 0.322 against 0.295 |
| mixed | at least as many arrivals | PASS | 0.157 against 0.109 |
| mixed | at most half the routes given up near a door (otherwise the doors need a rule) | FAIL | 0.098 against 0.125 |
