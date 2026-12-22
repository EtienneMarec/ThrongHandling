# Track B1g: is the day still a good one with levels of detail?

10,000 people, 5 seeds. Full: every walker decides its velocity at every tick (results/b1d). Levels: those measured in results/b1e, every 4 ticks beyond 40 m from the middle of the village, without looking at the others beyond 80 m. Counts, not times: valid on a busy machine. Commit d26eef6, 2026-12-22T20:47:58.

| Criterion, on the worst seed | State machine, full | State machine, levels | Behavior tree, full | Behavior tree, levels | Utility, full | Utility, levels |
|---|---:|---:|---:|---:|---:|---:|
| no conflict of reservation, checked at every tick | PASS, 0 ticks | PASS, 0 ticks | PASS, 0 ticks | PASS, 0 ticks | PASS, 0 ticks | PASS, 0 ticks |
| nobody with a hunger of zero for more than 3 h in a row | PASS, 0 people | PASS, 0 people | PASS, 0 people | PASS, 0 people | PASS, 0 people | PASS, 0 people |
| at least 95 % sleep 6 h or more | PASS, 97.9% | PASS, 97.3% | PASS, 97.5% | PASS, 97.3% | PASS, 98.8% | PASS, 99.0% |
| at least 90 % are at work for 80 % of their hours | PASS, 96.8% | PASS, 97.3% | PASS, 96.8% | PASS, 97.3% | PASS, 96.9% | PASS, 97.4% |
| less than 5 % of the waking time blocked on the way | PASS, 0.9% | PASS, 0.5% | PASS, 0.9% | PASS, 0.5% | PASS, 0.8% | PASS, 0.5% |
| less than 5 % of the waking time with nothing to do | PASS, 0.2% | PASS, 0.2% | PASS, 0.2% | PASS, 0.2% | PASS, 0.0% | PASS, 0.0% |
| at most 1 action given up without cause, per person | PASS, 0.93 | PASS, 0.93 | PASS, 0.93 | PASS, 0.93 | PASS, 0.74 | PASS, 0.72 |
| at least 95 % wash in the day | PASS, 100.0% | PASS, 100.0% | PASS, 100.0% | PASS, 100.0% | PASS, 100.0% | PASS, 100.0% |

| Median seed | State machine, full | State machine, levels | Behavior tree, full | Behavior tree, levels | Utility, full | Utility, levels |
|---|---:|---:|---:|---:|---:|---:|
| hours asleep | 7.73 | 7.74 | 7.73 | 7.74 | 7.66 | 7.64 |
| hours at work | 7.58 | 7.61 | 7.58 | 7.61 | 7.60 | 7.64 |
| hours with others | 3.63 | 3.65 | 3.63 | 3.65 | 3.64 | 3.65 |
| hours walking | 3.88 | 3.85 | 3.88 | 3.85 | 3.97 | 3.94 |
| share of the waking time blocked | 0.65% | 0.36% | 0.65% | 0.36% | 0.63% | 0.33% |
| most people walking at once | 6,016 | 5,833 | 6,016 | 5,833 | 5,864 | 5,300 |

- Same final state on 2 and 4 threads (state machine, seed 1, levels): PASS.
