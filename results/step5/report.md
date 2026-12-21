# Step 5: obstacles and path-finding in the city

Machine: 13th Gen Intel(R) Core(TM) i7-13650HX, 20 logical CPUs, AC power: True, CPU load before measuring: 7.1%, bench pinned to CPUs 0xfff (performance cores), power mode on AC: best performance, commit c3475d2, 2026-12-21T22:12:00.

## Checks

| Check | Result | Detail |
|---|---|---|
| city-astar, 3000 agents, seed 1 run twice: fingerprint equal at every tick (900 ticks) | PASS | `final 8f573308ec89e375 / 8f573308ec89e375` |
| city-astar, 3000 agents, seed 1 vs seed 2: final fingerprints differ | PASS | `final 8f573308ec89e375 / 6f2751394df18e4a` |
| compare mode, city-astar vs city-astar, every tick, field by field | PASS | `IDENTICAL city-astar vs city-astar over 900 ticks, fingerprint=8f573308ec89e375` |
| city-hpa, 3000 agents, seed 1 run twice: fingerprint equal at every tick (900 ticks) | PASS | `final cc8ba776357ae4bb / cc8ba776357ae4bb` |
| city-hpa, 3000 agents, seed 1 vs seed 2: final fingerprints differ | PASS | `final cc8ba776357ae4bb / f2b8226d2c98c591` |
| compare mode, city-hpa vs city-hpa, every tick, field by field | PASS | `IDENTICAL city-hpa vs city-hpa over 900 ticks, fingerprint=cc8ba776357ae4bb` |
| city-flow, 3000 agents, seed 1 run twice: fingerprint equal at every tick (900 ticks) | PASS | `final 7f854cbe510eef1a / 7f854cbe510eef1a` |
| city-flow, 3000 agents, seed 1 vs seed 2: final fingerprints differ | PASS | `final 7f854cbe510eef1a / 8a934671833a8de0` |
| compare mode, city-flow vs city-flow, every tick, field by field | PASS | `IDENTICAL city-flow vs city-flow over 900 ticks, fingerprint=7f854cbe510eef1a` |
| valid paths: never through a wall or a wall corner, A* optimal, HPA* and flow fields checked against Dijkstra, agents never inside a wall (ctest: test_astar, test_hpa, test_flow_field, test_city_sim) | PASS | `run by the build step (ctest)` |
| single requests: every start reaches its goal (connected city) | PASS | `36 runs` |
| simulation sweep: same final fingerprint in every run of each configuration | PASS | `18 configurations` |

## Cost of one request

Random start and goal cells (A*, HPA* with clusters of 16 cells), random destinations (flow field: one whole field), whole request in one slice, no agents. Median over 3 runs of each statistic.

| Method | World | Median | p99 | Median work | p99 work | ns per work unit | Setup |
|---|---:|---:|---:|---:|---:|---:|---:|
| A* | 200 m | 0.271 ms | 2.202 ms | 1,965 | 16,072 | 132 | none |
| A* | 400 m | 0.815 ms | 7.177 ms | 5,452 | 49,212 | 149 | none |
| A* | 800 m | 2.915 ms | 28.221 ms | 18,053 | 172,891 | 157 | none |
| A* | 1265 m | 9.527 ms | 66.393 ms | 58,951 | 370,559 | 167 | none |
| HPA* | 200 m | 0.043 ms | 0.154 ms | 494 | 1,201 | 97 | 16 ms |
| HPA* | 400 m | 0.074 ms | 0.419 ms | 686 | 2,602 | 123 | 70 ms |
| HPA* | 800 m | 0.234 ms | 1.946 ms | 1,571 | 10,695 | 161 | 275 ms |
| HPA* | 1265 m | 0.529 ms | 4.115 ms | 3,242 | 22,369 | 175 | 706 ms |
| flow field | 200 m | 2.380 ms | 2.557 ms | 37,032 | 37,032 | 65 | none |
| flow field | 400 m | 10.330 ms | 10.746 ms | 148,990 | 148,990 | 69 | none |
| flow field | 800 m | 44.305 ms | 49.568 ms | 584,772 | 584,772 | 77 | none |
| flow field | 1265 m | 118.416 ms | 128.267 ms | 1,469,583 | 1,469,583 | 82 | none |

HPA* cluster size, 800 m world:

| Cluster | Median | p99 | Median work | Setup |
|---:|---:|---:|---:|---:|
| 8 | 0.615 ms | 5.284 ms | 3,766 | 236 ms |
| 16 | 0.226 ms | 1.904 ms | 1,571 | 271 ms |
| 32 | 0.191 ms | 0.866 ms | 1,960 | 396 ms |

## The simulation

Path budget 20,000 work units per tick, 1800 warm-up ticks then 1200 measured, 3 runs. Tick time includes steering (scalar, single thread, the reference of this layer).

| Method | Destinations | Agents | Median tick | p99 tick | Path work per tick | Routes per s | Wait p50 | Wait p99 | Backlog at the end | Given up per agent per min |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| A* | 1 | 5,000 | 1.90 ms | 2.65 ms | 910 | 71.3 | 0.00 s | 0.02 s | 0 | 0.48 |
| A* | 1 | 20,000 | 8.11 ms | 10.08 ms | 18,172 | 439.9 | 34.30 s | 43.32 s | 0 | 0.13 |
| A* | 10 | 5,000 | 1.57 ms | 2.51 ms | 847 | 55.8 | 0.00 s | 0.02 s | 0 | 0.28 |
| A* | 10 | 20,000 | 7.03 ms | 8.49 ms | 20,000 | 345.9 | 40.22 s | 49.78 s | 4,670 | 0.10 |
| A* | 100 | 5,000 | 1.48 ms | 2.33 ms | 678 | 49.7 | 0.00 s | 0.02 s | 0 | 0.26 |
| A* | 100 | 20,000 | 6.75 ms | 7.79 ms | 20,000 | 296.1 | 40.00 s | 49.73 s | 6,548 | 0.09 |
| HPA* | 1 | 5,000 | 1.79 ms | 2.16 ms | 639 | 76.0 | 0.00 s | 0.02 s | 0 | 0.47 |
| HPA* | 1 | 20,000 | 7.62 ms | 9.76 ms | 2,305 | 239.3 | 0.00 s | 0.02 s | 0 | 0.51 |
| HPA* | 10 | 5,000 | 1.55 ms | 1.88 ms | 446 | 59.0 | 0.00 s | 0.02 s | 0 | 0.30 |
| HPA* | 10 | 20,000 | 6.66 ms | 8.21 ms | 1,786 | 187.3 | 0.00 s | 0.02 s | 0 | 0.36 |
| HPA* | 100 | 5,000 | 1.49 ms | 1.81 ms | 431 | 54.5 | 0.00 s | 0.02 s | 0 | 0.27 |
| HPA* | 100 | 20,000 | 6.64 ms | 8.45 ms | 1,720 | 179.3 | 0.00 s | 0.02 s | 0 | 0.35 |
| flow field | 1 | 5,000 | 1.37 ms | 1.66 ms | 0 | 49.8 | 0.00 s | 0.00 s | 0 | 0.27 |
| flow field | 1 | 20,000 | 5.73 ms | 6.45 ms | 0 | 232.7 | 0.00 s | 0.00 s | 0 | 0.62 |
| flow field | 10 | 5,000 | 1.19 ms | 1.44 ms | 0 | 42.6 | 0.00 s | 0.00 s | 0 | 0.26 |
| flow field | 10 | 20,000 | 5.23 ms | 6.05 ms | 0 | 117.2 | 0.00 s | 0.00 s | 0 | 0.29 |
| flow field | 100 | 5,000 | 1.15 ms | 1.44 ms | 0 | 42.4 | 0.00 s | 0.00 s | 0 | 0.25 |
| flow field | 100 | 20,000 | 5.29 ms | 6.32 ms | 0 | 117.3 | 0.00 s | 0.00 s | 0 | 0.29 |

Cold start: the first 30 s from tick 0, every agent asking at once (one run: waits and work do not depend on timing).

| Method | Destinations | Agents | Wait p50 | Wait p99 | Longest wait | Backlog after 30 s | Arrivals per agent per min (steady) |
|---|---:|---:|---:|---:|---:|---:|---:|
| A* | 1 | 5,000 | 1.55 s | 4.00 s | 4.05 s | 0 | 0.27 |
| A* | 1 | 20,000 | 15.12 s | 29.77 s | 29.98 s | 6,989 | 0.07 |
| A* | 10 | 5,000 | 1.57 s | 3.72 s | 3.75 s | 0 | 0.28 |
| A* | 10 | 20,000 | 14.87 s | 29.67 s | 29.98 s | 10,516 | 0.03 |
| A* | 100 | 5,000 | 1.42 s | 3.23 s | 3.28 s | 0 | 0.26 |
| A* | 100 | 20,000 | 15.22 s | 29.73 s | 29.98 s | 11,544 | 0.02 |
| HPA* | 1 | 5,000 | 0.80 s | 2.12 s | 2.15 s | 0 | 0.32 |
| HPA* | 1 | 20,000 | 4.25 s | 9.85 s | 9.97 s | 0 | 0.08 |
| HPA* | 10 | 5,000 | 0.77 s | 1.88 s | 1.92 s | 0 | 0.28 |
| HPA* | 10 | 20,000 | 4.27 s | 9.75 s | 9.87 s | 0 | 0.07 |
| HPA* | 100 | 5,000 | 0.80 s | 1.95 s | 1.98 s | 0 | 0.28 |
| HPA* | 100 | 20,000 | 4.22 s | 9.63 s | 9.73 s | 0 | 0.07 |
| flow field | 1 | 5,000 | 0.00 s | 0.00 s | 0.00 s | 0 | 0.32 |
| flow field | 1 | 20,000 | 0.05 s | 0.05 s | 0.05 s | 0 | 0.08 |
| flow field | 10 | 5,000 | 0.07 s | 0.15 s | 0.15 s | 0 | 0.25 |
| flow field | 10 | 20,000 | 0.30 s | 0.62 s | 0.62 s | 0 | 0.06 |
| flow field | 100 | 5,000 | 0.70 s | 1.57 s | 1.58 s | 0 | 0.26 |
| flow field | 100 | 20,000 | 2.85 s | 6.13 s | 6.20 s | 0 | 0.06 |

Work units: node expansions (A*), cells settled by the cluster searches plus abstract nodes expanded (HPA*), cells settled (flow field: one whole field per destination, shared by every agent going there). The path budget counts these units, never time. HPA* builds its abstract graph once before the first tick (setup, not in the budget). Every agent asks for a route at tick 0; the warm-up lets the service work through that burst, and the backlog column says whether it did. Waits are counted for the routes served in the measured window. 'Given up' counts routes abandoned after less than 1 m of progress in 5 s: dense crowds jam in doors and around destinations, which only local avoidance (step 6) can fix.
