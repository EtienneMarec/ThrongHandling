# Track B1: a day in the life of 10,000 people

From 6:00 to 6:00 the next day, full simulation (no levels of detail), 5 seeds. Counts, not times: valid on a busy machine. Commit 5f5a568, 2026-12-22T11:14:51.

| Criterion, on the worst seed | State machine | Behavior tree | Utility | Random (control) |
|---|---:|---:|---:|---:|
| no conflict of reservation, checked at every tick | PASS, 0 ticks | PASS, 0 ticks | PASS, 0 ticks | PASS, 0 ticks |
| nobody with a hunger of zero for more than 3 h in a row | PASS, 0 people | PASS, 0 people | PASS, 0 people | FAIL, 817 people |
| at least 95 % sleep 6 h or more | PASS, 98.2% | PASS, 97.8% | PASS, 98.8% | FAIL, 62.5% |
| at least 90 % are at work for 80 % of their hours | PASS, 96.0% | PASS, 96.0% | PASS, 98.5% | FAIL, 0.2% |
| less than 5 % of the waking time blocked on the way | PASS, 0.8% | PASS, 0.8% | PASS, 0.7% | PASS, 1.3% |
| less than 5 % of the waking time with nothing to do | PASS, 0.5% | PASS, 0.5% | PASS, 0.0% | PASS, 0.0% |
| at most 1 action given up without cause, per person | PASS, 0.54 | PASS, 0.54 | PASS, 0.74 | PASS, 0.47 |

| Hours per person, median seed | State machine | Behavior tree | Utility | Random (control) |
|---|---:|---:|---:|---:|
| asleep | 7.7 | 7.8 | 7.7 | 5.6 |
| at work | 7.6 | 7.6 | 7.7 | 3.9 |
| eating | 0.9 | 0.9 | 0.9 | 4.1 |
| with others | 4.2 | 4.2 | 4.3 | 4.0 |
| walking | 3.5 | 3.5 | 3.5 | 6.4 |
| nothing to do | 0.0 | 0.0 | 0.0 | 0.0 |

- The random control fails on needs or on work, as it must: PASS.
- Same final state on 2 and 4 threads (state machine, seed 1): PASS.
