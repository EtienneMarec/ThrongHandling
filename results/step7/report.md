# Step 7: level of detail of the AI

Commit d6dddf5 (dirty), 2026-12-22T08:25:03. City, ORCA and routes that avoid the crowd, 20,000 agents at 0.25 per m², camera in the middle. Medians over 5 seeds, 60 s counted after 60 s. These counts depend on the seed only. Same bits as the scalar version for 1, 2 and 6 threads: checked by ctest (test_city_sim).

| Setting | Arrivals per agent per min | Given up | Useful speed | Misplaced agents | Overlaps per agent near the camera | their depth p99 | Neighbor tests per agent per tick |
|---|---:|---:|---:|---:|---:|---:|---:|
| full | 0.203 | 0.145 | 1.016 m/s | 0.0 % | 0.232 | 0.7 cm | 89.2 |
| full, disturbed | 0.201 | 0.141 | 1.001 m/s | 4.6 % | 0.209 | 0.7 cm | 86.6 |
| 1/4 | 0.189 | 0.190 | 1.016 m/s | 5.3 % | 0.274 | 0.8 cm | 33.5 |
| 1/4, 1/16 | 0.174 | 0.214 | 1.009 m/s | 6.1 % | 0.257 | 1.1 cm | 24.4 |
| 1/4, 1/16, abstract | 0.173 | 0.153 | 0.978 m/s | 7.5 % | 0.198 | 0.9 cm | 22.0 |
| 1/4, abstract | 0.189 | 0.079 | 0.955 m/s | 8.4 % | 0.182 | 0.9 cm | 18.7 |

1/4: agents more than 40 m away decide every 4 ticks. 1/16: more than 80 m away, every 16 ticks. Abstract: more than 120 m away (80 m without 1/16), every 16 ticks and without looking at the others. Everybody moves at every tick. Disturbed: the full simulation, but the few agents more than 190 m away decide every 4 ticks; what it changes is chance. Useful speed: straight-line distance over travel time, median of the routes walked to their end. Misplaced: share of the agents to move to get the density map of the full simulation (tiles of 10 m, mean over the minute). Near: within 40 m.

## Cost

CPU load before measuring: 5.1 %, AC power: True. 300 ticks after 10 s, 3 runs pooled, seed 1. Points measured again because one run was disturbed: 0 of 50; still disturbed after 4 attempts (last attempt kept): none.

| Setting | Threads | Agents | Median tick | p99 tick | ns per agent |
|---|---:|---:|---:|---:|---:|
| full | 1 | 2,000 | 2.61 ms | 3.15 ms | 1304 |
| 1/4 | 1 | 2,000 | 2.49 ms | 3.04 ms | 1243 |
| 1/4, 1/16 | 1 | 2,000 | 2.48 ms | 3.02 ms | 1238 |
| 1/4, 1/16, abstract | 1 | 2,000 | 2.44 ms | 2.93 ms | 1222 |
| 1/4, abstract | 1 | 2,000 | 2.46 ms | 2.96 ms | 1231 |
| full | 1 | 5,000 | 5.08 ms | 5.85 ms | 1016 |
| 1/4 | 1 | 5,000 | 3.04 ms | 3.59 ms | 608 |
| 1/4, 1/16 | 1 | 5,000 | 3.00 ms | 3.68 ms | 600 |
| 1/4, 1/16, abstract | 1 | 5,000 | 3.00 ms | 3.69 ms | 600 |
| 1/4, abstract | 1 | 5,000 | 2.98 ms | 3.67 ms | 596 |
| full | 1 | 10,000 | 9.50 ms | 10.71 ms | 950 |
| 1/4 | 1 | 10,000 | 4.44 ms | 5.67 ms | 444 |
| 1/4, 1/16 | 1 | 10,000 | 3.65 ms | 4.44 ms | 365 |
| 1/4, 1/16, abstract | 1 | 10,000 | 3.68 ms | 4.42 ms | 368 |
| 1/4, abstract | 1 | 10,000 | 3.41 ms | 4.08 ms | 341 |
| full | 1 | 20,000 | 17.80 ms | 19.63 ms | 890 |
| 1/4 | 1 | 20,000 | 6.45 ms | 7.72 ms | 322 |
| 1/4, 1/16 | 1 | 20,000 | 4.24 ms | 5.22 ms | 212 |
| 1/4, 1/16, abstract | 1 | 20,000 | 3.88 ms | 4.86 ms | 194 |
| 1/4, abstract | 1 | 20,000 | 3.44 ms | 4.30 ms | 172 |
| full | 6 | 5,000 | 1.96 ms | 2.45 ms | 392 |
| 1/4 | 6 | 5,000 | 1.50 ms | 1.92 ms | 301 |
| 1/4, 1/16 | 6 | 5,000 | 1.50 ms | 1.99 ms | 300 |
| 1/4, 1/16, abstract | 6 | 5,000 | 1.51 ms | 1.93 ms | 303 |
| 1/4, abstract | 6 | 5,000 | 1.51 ms | 1.97 ms | 303 |
| full | 6 | 10,000 | 2.84 ms | 3.56 ms | 284 |
| 1/4 | 6 | 10,000 | 1.81 ms | 2.24 ms | 181 |
| 1/4, 1/16 | 6 | 10,000 | 1.70 ms | 2.06 ms | 170 |
| 1/4, 1/16, abstract | 6 | 10,000 | 1.70 ms | 2.11 ms | 170 |
| 1/4, abstract | 6 | 10,000 | 1.65 ms | 2.01 ms | 165 |
| full | 6 | 20,000 | 4.43 ms | 5.21 ms | 222 |
| 1/4 | 6 | 20,000 | 2.30 ms | 2.78 ms | 115 |
| 1/4, 1/16 | 6 | 20,000 | 1.88 ms | 2.39 ms | 94 |
| 1/4, 1/16, abstract | 6 | 20,000 | 1.79 ms | 2.27 ms | 89 |
| 1/4, abstract | 6 | 20,000 | 1.73 ms | 2.16 ms | 86 |
| full | 6 | 40,000 | 7.70 ms | 9.07 ms | 192 |
| 1/4 | 6 | 40,000 | 3.36 ms | 4.02 ms | 84 |
| 1/4, 1/16 | 6 | 40,000 | 2.31 ms | 2.88 ms | 58 |
| 1/4, 1/16, abstract | 6 | 40,000 | 2.04 ms | 2.64 ms | 51 |
| 1/4, abstract | 6 | 40,000 | 1.95 ms | 2.47 ms | 49 |
| full | 6 | 80,000 | 14.92 ms | 16.72 ms | 186 |
| 1/4 | 6 | 80,000 | 5.43 ms | 6.42 ms | 68 |
| 1/4, 1/16 | 6 | 80,000 | 3.00 ms | 3.84 ms | 38 |
| 1/4, 1/16, abstract | 6 | 80,000 | 2.30 ms | 3.13 ms | 29 |
| 1/4, abstract | 6 | 80,000 | 2.21 ms | 3.01 ms | 28 |
| full | 6 | 160,000 | 30.32 ms | 34.12 ms | 190 |
| 1/4 | 6 | 160,000 | 10.24 ms | 12.33 ms | 64 |
| 1/4, 1/16 | 6 | 160,000 | 4.74 ms | 6.40 ms | 30 |
| 1/4, 1/16, abstract | 6 | 160,000 | 3.08 ms | 4.97 ms | 19 |
| 1/4, abstract | 6 | 160,000 | 3.00 ms | 4.55 ms | 19 |

Agents in the budget (p99 at most 4 ms):

| Setting | Threads | Largest measured under budget | Interpolated crossing |
|---|---:|---:|---:|
| full | 1 | 2,000 | 2,846 |
| full | 6 | 10,000 | 12,337 |
| 1/4 | 1 | 5,000 | 5,885 |
| 1/4 | 6 | 20,000 | 39,552 |
| 1/4, 1/16 | 1 | 5,000 | 6,806 |
| 1/4, 1/16 | 6 | 80,000 | 84,616 |
| 1/4, 1/16, abstract | 1 | 5,000 | 6,812 |
| 1/4, 1/16, abstract | 6 | 80,000 | 115,497 |
| 1/4, abstract | 1 | 5,000 | 8,743 |
| 1/4, abstract | 6 | 80,000 | 128,926 |

## Criteria

Fixed before measuring, against the full simulation. The setting without 1/16 was added after trying the three others on other seeds.

| Setting | Criterion | Result | Measured |
|---|---|---|---|
| 1/4 | arrivals and useful speed within 10 % | PASS | -6.8 %, +0.0 % |
| 1/4 | misplaced agents at most 5 points above the noise | PASS | 5.3 % against 4.6 % |
| 1/4 | near the camera: at most 1.5 times the overlaps, depth p99 under 5 cm | PASS | 1.18 times, 0.8 cm |
| 1/4 | at least twice as many agents in the budget on 6 threads | PASS | 3.21 times |
| 1/4, 1/16 | arrivals and useful speed within 10 % | FAIL | -14.1 %, -0.7 % |
| 1/4, 1/16 | misplaced agents at most 5 points above the noise | PASS | 6.1 % against 4.6 % |
| 1/4, 1/16 | near the camera: at most 1.5 times the overlaps, depth p99 under 5 cm | PASS | 1.11 times, 1.1 cm |
| 1/4, 1/16 | at least twice as many agents in the budget on 6 threads | PASS | 6.86 times |
| 1/4, 1/16, abstract | arrivals and useful speed within 10 % | FAIL | -14.5 %, -3.8 % |
| 1/4, 1/16, abstract | misplaced agents at most 5 points above the noise | PASS | 7.5 % against 4.6 % |
| 1/4, 1/16, abstract | near the camera: at most 1.5 times the overlaps, depth p99 under 5 cm | PASS | 0.85 times, 0.9 cm |
| 1/4, 1/16, abstract | at least twice as many agents in the budget on 6 threads | PASS | 9.36 times |
| 1/4, abstract | arrivals and useful speed within 10 % | PASS | -6.7 %, -6.0 % |
| 1/4, abstract | misplaced agents at most 5 points above the noise | PASS | 8.4 % against 4.6 % |
| 1/4, abstract | near the camera: at most 1.5 times the overlaps, depth p99 under 5 cm | PASS | 0.79 times, 0.9 cm |
| 1/4, abstract | at least twice as many agents in the budget on 6 threads | PASS | 10.45 times |
