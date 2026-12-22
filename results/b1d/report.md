# Track B1: a day in the life of 10,000 people

From 6:00 to 6:00 the next day, full simulation (no levels of detail), 5 seeds. Counts, not times: valid on a busy machine. Commit 60eb1da, 2026-12-22T13:58:14.

| Criterion, on the worst seed | State machine | Behavior tree | Utility | Random (control) |
|---|---:|---:|---:|---:|
| no conflict of reservation, checked at every tick | PASS, 0 ticks | PASS, 0 ticks | PASS, 0 ticks | PASS, 0 ticks |
| nobody with a hunger of zero for more than 3 h in a row | PASS, 0 people | PASS, 0 people | PASS, 0 people | FAIL, 1790 people |
| at least 95 % sleep 6 h or more | PASS, 97.9% | PASS, 97.5% | PASS, 98.8% | FAIL, 58.4% |
| at least 90 % are at work for 80 % of their hours | PASS, 96.8% | PASS, 96.8% | PASS, 96.9% | FAIL, 0.2% |
| less than 5 % of the waking time blocked on the way | PASS, 0.9% | PASS, 0.9% | PASS, 0.8% | PASS, 1.4% |
| less than 5 % of the waking time with nothing to do | PASS, 0.2% | PASS, 0.2% | PASS, 0.0% | PASS, 0.0% |
| at most 1 action given up without cause, per person | PASS, 0.93 | PASS, 0.93 | PASS, 0.74 | PASS, 0.48 |
| at least 95 % wash in the day | PASS, 100.0% | PASS, 100.0% | PASS, 100.0% | FAIL, 94.0% |

| Hours per person, median seed | State machine | Behavior tree | Utility | Random (control) |
|---|---:|---:|---:|---:|
| asleep | 7.7 | 7.7 | 7.7 | 6.0 |
| at work | 7.6 | 7.6 | 7.6 | 4.2 |
| eating | 0.9 | 0.9 | 0.9 | 3.1 |
| with others | 3.6 | 3.6 | 3.6 | 3.1 |
| washing | 0.2 | 0.2 | 0.2 | 2.3 |
| walking | 3.9 | 3.9 | 4.0 | 5.3 |
| nothing to do | 0.0 | 0.0 | 0.0 | 0.0 |

- The random control fails on needs or on work, as it must: PASS.
- Same final state on 2 and 4 threads (state machine, seed 1): PASS.
