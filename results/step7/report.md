# Step 7: level of detail of the AI

Commit 616b861 (dirty), 2026-12-22T07:38:30. City, ORCA and routes that avoid the crowd, 20,000 agents at 0.25 per m², camera in the middle. Medians over 5 seeds, 60 s counted after 60 s. These counts depend on the seed only. Same bits as the scalar version for 1, 2 and 6 threads: checked by ctest (test_city_sim).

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

CPU load before measuring: 8.3 %, AC power: True. 300 ticks after 10 s, 3 runs pooled, seed 1. Points measured again because one run was disturbed: 0 of 45; still disturbed after 4 attempts (last attempt kept): none.

| Setting | Threads | Agents | Median tick | p99 tick | ns per agent |
|---|---:|---:|---:|---:|---:|
| full | 1 | 2,000 | 2.62 ms | 3.11 ms | 1308 |
| 1/4 | 1 | 2,000 | 2.45 ms | 3.00 ms | 1225 |
| 1/4, 1/16 | 1 | 2,000 | 2.46 ms | 2.99 ms | 1232 |
| 1/4, 1/16, abstract | 1 | 2,000 | 2.44 ms | 2.93 ms | 1220 |
| 1/4, abstract | 1 | 2,000 | 2.43 ms | 2.99 ms | 1217 |
| full | 1 | 5,000 | 5.06 ms | 6.12 ms | 1013 |
| 1/4 | 1 | 5,000 | 2.99 ms | 3.67 ms | 598 |
| 1/4, 1/16 | 1 | 5,000 | 2.96 ms | 3.61 ms | 592 |
| 1/4, 1/16, abstract | 1 | 5,000 | 2.97 ms | 3.77 ms | 595 |
| 1/4, abstract | 1 | 5,000 | 2.99 ms | 3.62 ms | 597 |
| full | 1 | 10,000 | 9.42 ms | 10.63 ms | 942 |
| 1/4 | 1 | 10,000 | 4.34 ms | 5.11 ms | 434 |
| 1/4, 1/16 | 1 | 10,000 | 3.69 ms | 4.45 ms | 369 |
| 1/4, 1/16, abstract | 1 | 10,000 | 3.67 ms | 4.44 ms | 367 |
| 1/4, abstract | 1 | 10,000 | 3.42 ms | 4.11 ms | 342 |
| full | 1 | 20,000 | 17.52 ms | 19.22 ms | 876 |
| 1/4 | 1 | 20,000 | 6.46 ms | 7.68 ms | 323 |
| 1/4, 1/16 | 1 | 20,000 | 4.23 ms | 5.17 ms | 211 |
| 1/4, 1/16, abstract | 1 | 20,000 | 3.83 ms | 4.80 ms | 191 |
| 1/4, abstract | 1 | 20,000 | 3.46 ms | 4.35 ms | 173 |
| full | 6 | 5,000 | 1.95 ms | 2.37 ms | 391 |
| 1/4 | 6 | 5,000 | 1.53 ms | 1.95 ms | 305 |
| 1/4, 1/16 | 6 | 5,000 | 1.52 ms | 1.92 ms | 305 |
| 1/4, 1/16, abstract | 6 | 5,000 | 1.53 ms | 1.90 ms | 305 |
| 1/4, abstract | 6 | 5,000 | 1.54 ms | 1.96 ms | 309 |
| full | 6 | 10,000 | 2.87 ms | 3.66 ms | 287 |
| 1/4 | 6 | 10,000 | 1.85 ms | 2.38 ms | 185 |
| 1/4, 1/16 | 6 | 10,000 | 1.72 ms | 2.24 ms | 172 |
| 1/4, 1/16, abstract | 6 | 10,000 | 1.73 ms | 2.19 ms | 173 |
| 1/4, abstract | 6 | 10,000 | 1.68 ms | 2.12 ms | 168 |
| full | 6 | 20,000 | 4.44 ms | 5.34 ms | 222 |
| 1/4 | 6 | 20,000 | 2.33 ms | 3.04 ms | 116 |
| 1/4, 1/16 | 6 | 20,000 | 1.91 ms | 2.66 ms | 96 |
| 1/4, 1/16, abstract | 6 | 20,000 | 1.84 ms | 2.57 ms | 92 |
| 1/4, abstract | 6 | 20,000 | 1.75 ms | 2.52 ms | 88 |
| full | 6 | 40,000 | 7.70 ms | 9.81 ms | 193 |
| 1/4 | 6 | 40,000 | 3.38 ms | 5.16 ms | 84 |
| 1/4, 1/16 | 6 | 40,000 | 2.32 ms | 4.09 ms | 58 |
| 1/4, 1/16, abstract | 6 | 40,000 | 2.05 ms | 3.74 ms | 51 |
| 1/4, abstract | 6 | 40,000 | 1.95 ms | 3.69 ms | 49 |
| full | 6 | 80,000 | 14.92 ms | 17.55 ms | 186 |
| 1/4 | 6 | 80,000 | 5.40 ms | 8.01 ms | 68 |
| 1/4, 1/16 | 6 | 80,000 | 3.02 ms | 5.49 ms | 38 |
| 1/4, 1/16, abstract | 6 | 80,000 | 2.35 ms | 4.71 ms | 29 |
| 1/4, abstract | 6 | 80,000 | 2.27 ms | 4.68 ms | 28 |

Agents in the budget (p99 at most 4 ms):

| Setting | Threads | Largest measured under budget | Interpolated crossing |
|---|---:|---:|---:|
| full | 1 | 2,000 | 2,816 |
| full | 6 | 10,000 | 11,794 |
| 1/4 | 1 | 5,000 | 5,986 |
| 1/4 | 6 | 20,000 | 28,663 |
| 1/4, 1/16 | 1 | 5,000 | 7,009 |
| 1/4, 1/16 | 6 | 20,000 | 38,643 |
| 1/4, 1/16, abstract | 1 | 5,000 | 6,451 |
| 1/4, 1/16, abstract | 6 | 40,000 | 48,916 |
| 1/4, abstract | 1 | 5,000 | 8,649 |
| 1/4, abstract | 6 | 40,000 | 50,654 |

## Criteria

Fixed before measuring, against the full simulation. The setting without 1/16 was added after trying the three others on other seeds.

| Setting | Criterion | Result | Measured |
|---|---|---|---|
| 1/4 | arrivals and useful speed within 10 % | PASS | -6.8 %, +0.0 % |
| 1/4 | misplaced agents at most 5 points above the noise | PASS | 5.3 % against 4.6 % |
| 1/4 | near the camera: at most 1.5 times the overlaps, depth p99 under 5 cm | PASS | 1.18 times, 0.8 cm |
| 1/4 | at least twice as many agents in the budget on 6 threads | PASS | 2.43 times |
| 1/4, 1/16 | arrivals and useful speed within 10 % | FAIL | -14.1 %, -0.7 % |
| 1/4, 1/16 | misplaced agents at most 5 points above the noise | PASS | 6.1 % against 4.6 % |
| 1/4, 1/16 | near the camera: at most 1.5 times the overlaps, depth p99 under 5 cm | PASS | 1.11 times, 1.1 cm |
| 1/4, 1/16 | at least twice as many agents in the budget on 6 threads | PASS | 3.28 times |
| 1/4, 1/16, abstract | arrivals and useful speed within 10 % | FAIL | -14.5 %, -3.8 % |
| 1/4, 1/16, abstract | misplaced agents at most 5 points above the noise | PASS | 7.5 % against 4.6 % |
| 1/4, 1/16, abstract | near the camera: at most 1.5 times the overlaps, depth p99 under 5 cm | PASS | 0.85 times, 0.9 cm |
| 1/4, 1/16, abstract | at least twice as many agents in the budget on 6 threads | PASS | 4.15 times |
| 1/4, abstract | arrivals and useful speed within 10 % | PASS | -6.7 %, -6.0 % |
| 1/4, abstract | misplaced agents at most 5 points above the noise | PASS | 8.4 % against 4.6 % |
| 1/4, abstract | near the camera: at most 1.5 times the overlaps, depth p99 under 5 cm | PASS | 0.79 times, 0.9 cm |
| 1/4, abstract | at least twice as many agents in the budget on 6 threads | PASS | 4.29 times |
