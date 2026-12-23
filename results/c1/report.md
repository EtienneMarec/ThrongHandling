# Track C1: a village that nobody watches

10,000 people, utility AI, 5 seed(s). Full: bodies everywhere, no levels of detail. Never watched: no bodies, a trip is an hour of arrival, decisions every 120 ticks. Watched every other 2 hours: one, then the other, with levels of detail when watched. Counts, not times: valid on a busy machine. Commit f0b39a6, 2026-12-23T05:05:13.

| Check | Result | Detail |
|---|---|---|
| same final state of the ten villages on 1, 2, 4 and 6 threads | PASS | 20 changes of village in 21,000 ticks |
| never watched: the eight criteria of B1 | PASS |  |
| never watched: every activity within 10% of the full village | PASS | at worst 2.5% |
| watched every other 2 hours: the eight criteria of B1 | PASS |  |
| watched every other 2 hours: every activity within 10% of the full village | PASS | at worst 2.6% |

| Criterion of results/b1d, on the worst seed | full | never watched | watched every other 2 hours |
|---|---:|---:|---:|
| no conflict of reservation, checked at every tick | PASS, 0 ticks | PASS, 0 ticks | PASS, 0 ticks |
| nobody with a hunger of zero for more than 3 h in a row | PASS, 0 people | PASS, 0 people | PASS, 0 people |
| at least 95 % sleep 6 h or more | PASS, 98.8% | PASS, 99.7% | PASS, 99.4% |
| at least 90 % are at work for 80 % of their hours | PASS, 96.9% | PASS, 97.8% | PASS, 96.6% |
| less than 5 % of the waking time blocked on the way | PASS, 0.8% | PASS, 0.0% | PASS, 0.3% |
| less than 5 % of the waking time with nothing to do | PASS, 0.0% | PASS, 0.0% | PASS, 0.0% |
| at most 1 action given up without cause, per person | PASS, 0.74 | PASS, 0.90 | PASS, 0.94 |
| at least 95 % wash in the day | PASS, 100.0% | PASS, 100.0% | PASS, 100.0% |

| Hours of the median person, median seed | full | never watched | watched every other 2 hours |
|---|---:|---:|---:|
| asleep | 7.72 | 7.80 (+1.0%) | 7.78 (+0.7%) |
| at work | 7.69 | 7.67 (-0.3%) | 7.65 (-0.6%) |
| eating | 0.82 | 0.81 (-1.5%) | 0.82 (-0.1%) |
| with others | 3.70 | 3.67 (-0.8%) | 3.71 (+0.5%) |
| washing | 0.24 | 0.24 (+2.5%) | 0.24 (+2.6%) |
| walking | 3.95 | 3.91 (-1.1%) | 3.93 (-0.5%) |

When a village changes, nobody is in a wall, nobody loses a place, and everyone is less than 5 m from where a constant speed would have put them: tests/test_village_day.cpp.
