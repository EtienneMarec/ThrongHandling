# Step 6d: separation, ORCA or both in the city

Commit cc1fbfc, 2026-12-22T03:00:13. Flow fields, 10 destinations, medians over 5 seeds, 60 s counted after 60 s. These counts depend on the seed only. Same bits as the scalar version for 1, 2 and 6 threads: checked by ctest (test_city_sim).

| Agents | Agents per m² | Method | Given up per agent per min (worst seed) | of which near a door | Arrivals per agent per min (worst seed) | Overlaps per agent per tick | Overlap depth p99 |
|---:|---:|---|---:|---:|---:|---:|---:|
| 20,000 | 0.25 | separation | 0.295 (0.298) | 0.125 | 0.109 (0.107) | 0.071 | 40 cm |
| 20,000 | 0.25 | ORCA | 0.978 (1.095) | 0.236 | 0.148 (0.141) | 0.619 | 0 cm |
| 20,000 | 0.25 | mixed | 0.385 (0.449) | 0.092 | 0.169 (0.160) | 0.259 | 35 cm |
| 20,000 | 0.25 | separation + crowd routes | 0.265 (0.289) | 0.121 | 0.107 (0.104) | 0.037 | 40 cm |
| 20,000 | 0.25 | ORCA + crowd routes | 0.145 (0.165) | 0.037 | 0.203 (0.192) | 0.093 | 1 cm |
| 20,000 | 0.25 | mixed + crowd routes | 0.137 (0.160) | 0.036 | 0.194 (0.191) | 0.060 | 33 cm |
| 5,000 | 0.25 | separation | 0.256 (0.315) | 0.127 | 0.404 (0.394) | 0.068 | 43 cm |
| 5,000 | 0.25 | ORCA | 1.472 (2.485) | 0.342 | 0.495 (0.326) | 0.607 | 1 cm |
| 5,000 | 0.25 | mixed | 0.368 (0.470) | 0.134 | 0.591 (0.510) | 0.202 | 36 cm |
| 5,000 | 0.25 | separation + crowd routes | 0.258 (0.301) | 0.116 | 0.391 (0.367) | 0.025 | 43 cm |
| 5,000 | 0.25 | ORCA + crowd routes | 0.058 (0.295) | 0.027 | 0.739 (0.662) | 0.017 | 29 cm |
| 5,000 | 0.25 | mixed + crowd routes | 0.076 (0.167) | 0.039 | 0.737 (0.679) | 0.021 | 35 cm |
| 5,000 | 0.1 | separation | 0.225 (0.277) | 0.121 | 0.257 (0.228) | 0.017 | 37 cm |
| 5,000 | 0.1 | ORCA | 0.084 (0.484) | 0.012 | 0.459 (0.418) | 0.063 | 1 cm |
| 5,000 | 0.1 | mixed | 0.116 (0.258) | 0.025 | 0.445 (0.381) | 0.053 | 31 cm |
| 5,000 | 0.1 | separation + crowd routes | 0.170 (0.235) | 0.078 | 0.259 (0.213) | 0.008 | 32 cm |
| 5,000 | 0.1 | ORCA + crowd routes | 0.023 (0.054) | 0.004 | 0.427 (0.369) | 0.007 | 22 cm |
| 5,000 | 0.1 | mixed + crowd routes | 0.026 (0.087) | 0.005 | 0.428 (0.363) | 0.010 | 24 cm |
| 5,000 | 0.05 | separation | 0.114 (0.152) | 0.046 | 0.190 (0.180) | 0.006 | 35 cm |
| 5,000 | 0.05 | ORCA | 0.019 (0.045) | 0.004 | 0.316 (0.315) | 0.017 | 1 cm |
| 5,000 | 0.05 | mixed | 0.027 (0.059) | 0.005 | 0.322 (0.311) | 0.015 | 20 cm |
| 5,000 | 0.05 | separation + crowd routes | 0.067 (0.107) | 0.028 | 0.187 (0.182) | 0.003 | 30 cm |
| 5,000 | 0.05 | ORCA + crowd routes | 0.008 (0.016) | 0.002 | 0.280 (0.268) | 0.003 | 23 cm |
| 5,000 | 0.05 | mixed + crowd routes | 0.008 (0.018) | 0.002 | 0.279 (0.265) | 0.003 | 14 cm |

Given up: less than 1 m of progress in 5 s, the agent draws another destination. Near a door: within 5 m of its middle. Overlaps: neighbors closer than 0.5 m, sampled every second; 50 cm deep means the same point. Mixed: ORCA, but separation for an agent with 6 neighbors or more within 1 m. Crowd routes: the flow fields are rebuilt in turn with an extra cost for crowded cells, higher against the crowd's direction.

## Cost

Not measured: the machine was busy or on battery.

## Criteria

Fixed before measuring, for 20,000 agents at 0.25 per m². The other rows were added after, to see where ORCA starts to jam.

| Method | Criterion | Result | Measured |
|---|---|---|---|
| ORCA | at most half the routes given up with separation | FAIL | 0.978 against 0.295 |
| ORCA | at least as many arrivals | PASS | 0.148 against 0.109 |
| ORCA | at most half the routes given up near a door (otherwise the doors need a rule) | FAIL | 0.236 against 0.125 |
| mixed | at most half the routes given up with separation | FAIL | 0.385 against 0.295 |
| mixed | at least as many arrivals | PASS | 0.169 against 0.109 |
| mixed | at most half the routes given up near a door (otherwise the doors need a rule) | FAIL | 0.092 against 0.125 |
| separation + crowd routes | at most half the routes given up with separation | FAIL | 0.265 against 0.295 |
| separation + crowd routes | at least as many arrivals | FAIL | 0.107 against 0.109 |
| separation + crowd routes | at most half the routes given up near a door (otherwise the doors need a rule) | FAIL | 0.121 against 0.125 |
| ORCA + crowd routes | at most half the routes given up with separation | PASS | 0.145 against 0.295 |
| ORCA + crowd routes | at least as many arrivals | PASS | 0.203 against 0.109 |
| ORCA + crowd routes | at most half the routes given up near a door (otherwise the doors need a rule) | PASS | 0.037 against 0.125 |
| mixed + crowd routes | at most half the routes given up with separation | PASS | 0.137 against 0.295 |
| mixed + crowd routes | at least as many arrivals | PASS | 0.194 against 0.109 |
| mixed + crowd routes | at most half the routes given up near a door (otherwise the doors need a rule) | PASS | 0.036 against 0.125 |
