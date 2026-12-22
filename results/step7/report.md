# Step 7: level of detail of the AI

Commit e333dba, 2026-12-22T03:42:24. City, ORCA and routes that avoid the crowd, 20,000 agents at 0.25 per m², camera in the middle. Medians over 5 seeds, 60 s counted after 60 s. These counts depend on the seed only. Same bits as the scalar version for 1, 2 and 6 threads: checked by ctest (test_city_sim).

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

Not measured: the machine was busy or on battery.

## Criteria

Fixed before measuring, against the full simulation. The setting without 1/16 was added after trying the three others on other seeds.

| Setting | Criterion | Result | Measured |
|---|---|---|---|
| 1/4 | arrivals and useful speed within 10 % | PASS | -6.8 %, +0.0 % |
| 1/4 | misplaced agents at most 5 points above the noise | PASS | 5.3 % against 4.6 % |
| 1/4 | near the camera: at most 1.5 times the overlaps, depth p99 under 5 cm | PASS | 1.18 times, 0.8 cm |
| 1/4 | at least twice as many agents in the budget on 6 threads | not measured | machine busy |
| 1/4, 1/16 | arrivals and useful speed within 10 % | FAIL | -14.1 %, -0.7 % |
| 1/4, 1/16 | misplaced agents at most 5 points above the noise | PASS | 6.1 % against 4.6 % |
| 1/4, 1/16 | near the camera: at most 1.5 times the overlaps, depth p99 under 5 cm | PASS | 1.11 times, 1.1 cm |
| 1/4, 1/16 | at least twice as many agents in the budget on 6 threads | not measured | machine busy |
| 1/4, 1/16, abstract | arrivals and useful speed within 10 % | FAIL | -14.5 %, -3.8 % |
| 1/4, 1/16, abstract | misplaced agents at most 5 points above the noise | PASS | 7.5 % against 4.6 % |
| 1/4, 1/16, abstract | near the camera: at most 1.5 times the overlaps, depth p99 under 5 cm | PASS | 0.85 times, 0.9 cm |
| 1/4, 1/16, abstract | at least twice as many agents in the budget on 6 threads | not measured | machine busy |
| 1/4, abstract | arrivals and useful speed within 10 % | PASS | -6.7 %, -6.0 % |
| 1/4, abstract | misplaced agents at most 5 points above the noise | PASS | 8.4 % against 4.6 % |
| 1/4, abstract | near the camera: at most 1.5 times the overlaps, depth p99 under 5 cm | PASS | 0.79 times, 0.9 cm |
| 1/4, abstract | at least twice as many agents in the budget on 6 threads | not measured | machine busy |
