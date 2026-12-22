# Track B1e: what the day of 10,000 people costs

Commit 7c65221, 2026-12-22T12:14:40, 13th Gen Intel(R) Core(TM) i7-13650HX, CPU load before measuring 8.0 %. 10,000 people, seed 1, levels of detail of step 7 (every 4 ticks beyond 40 m, without looking at the others beyond 80 m), 172,800 ticks from 6:00, median of 3 run(s).

| Whole day | Threads | Tick, median | Tick, p99 | Decisions, median | Decisions, p99 | Worst hour, p99 of the tick |
|---|---:|---:|---:|---:|---:|---:|
| State machine | 6 | 0.29 ms | 0.72 ms | 0.013 ms | 0.028 ms | 0.83 ms, from 12:00 |
| Behavior tree | 6 | 0.32 ms | 0.79 ms | 0.016 ms | 0.032 ms | 0.89 ms, from 12:00 |
| Utility | 6 | 0.34 ms | 0.77 ms | 0.016 ms | 0.072 ms | 0.89 ms, from 12:00 |
| State machine | 1 | 1.01 ms | 3.00 ms | 0.053 ms | 0.116 ms | 3.31 ms, from 12:00 |

Decisions: needs, search for a place, choice and reservations of a tick, about a thirtieth of the people.

| ns per decision, on the same situations | median of the hours | 7:00 | 10:00 | 13:00 | 16:00 | 19:00 | 22:00 | 1:00 | 4:00 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| State machine | 12.6 | 13.3 | 5.9 | 11.4 | 6.4 | 11.9 | 15.6 | 14.3 | 14.7 |
| Behavior tree | 33.8 | 34.5 | 18.5 | 30.6 | 19.1 | 40.1 | 34.0 | 33.6 | 34.0 |
| Utility | 33.5 | 35.3 | 23.0 | 34.5 | 23.4 | 26.8 | 40.9 | 33.8 | 33.2 |
| Random (control) | 5.5 | 6.2 | 5.0 | 6.4 | 5.0 | 5.6 | 5.5 | 5.2 | 5.5 |
| Finding the candidates | 125.2 | 202.6 | 118.1 | 166.2 | 122.2 | 135.5 | 124.2 | 124.9 | 125.4 |

The same 10,000 situations, met by the state machine at 8 hours, on one thread, already in the cache. The search for candidates is the same for all.

| Criterion, fixed before the runs | Result | Detail |
|---|---|---|
| same final state in every run of an architecture, on 1 and 6 threads | PASS |  |
| State machine: tick p99 of at most 4 ms on 6 threads | PASS | 0.72 ms |
| State machine: decisions p99 of at most 0.4 ms on 6 threads | PASS | 0.028 ms |
| Behavior tree: tick p99 of at most 4 ms on 6 threads | PASS | 0.79 ms |
| Behavior tree: decisions p99 of at most 0.4 ms on 6 threads | PASS | 0.032 ms |
| Utility: tick p99 of at most 4 ms on 6 threads | PASS | 0.77 ms |
| Utility: decisions p99 of at most 0.4 ms on 6 threads | PASS | 0.072 ms |
