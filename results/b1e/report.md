# Track B1e: what the day of 10,000 people costs

Commit 3bb1c6b, 2026-12-23T01:17:32, 13th Gen Intel(R) Core(TM) i7-13650HX, CPU load before measuring 9.3 %. 10,000 people, seed 1, levels of detail of step 7 (every 4 ticks beyond 40 m, without looking at the others beyond 80 m), 172,800 ticks from 6:00, median of 3 run(s).

| Whole day | Threads | Tick, median | Tick, p99 | Decisions, median | Decisions, p99 | Worst hour, p99 of the tick |
|---|---:|---:|---:|---:|---:|---:|
| State machine | 6 | 0.34 ms | 0.81 ms | 0.015 ms | 0.050 ms | 0.90 ms, from 22:00 |
| Behavior tree | 6 | 0.37 ms | 0.84 ms | 0.017 ms | 0.054 ms | 0.95 ms, from 12:00 |
| Utility | 6 | 0.39 ms | 0.89 ms | 0.018 ms | 0.056 ms | 1.06 ms, from 12:00 |
| State machine | 1 | 1.21 ms | 3.17 ms | 0.062 ms | 0.210 ms | 3.42 ms, from 12:00 |

Decisions: needs, search for a place, choice and reservations of a tick, about a thirtieth of the people.

| ns per decision, on the same situations | median of the hours | 7:00 | 10:00 | 13:00 | 16:00 | 19:00 | 22:00 | 1:00 | 4:00 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| State machine | 13.7 | 13.6 | 6.1 | 12.8 | 6.8 | 14.5 | 15.2 | 13.8 | 13.8 |
| Behavior tree | 36.7 | 40.0 | 21.5 | 34.4 | 22.8 | 47.7 | 38.7 | 36.4 | 37.1 |
| Utility | 35.1 | 37.7 | 21.3 | 35.1 | 22.3 | 44.1 | 44.6 | 35.0 | 35.1 |
| Random (control) | 5.7 | 6.5 | 5.1 | 6.7 | 5.3 | 5.8 | 5.8 | 5.3 | 5.7 |
| Finding the candidates | 140.2 | 180.5 | 134.2 | 168.9 | 140.7 | 302.0 | 139.8 | 130.6 | 133.3 |

The same 10,000 situations, met by the state machine at 8 hours, on one thread, already in the cache. The search for candidates is the same for all.

| Criterion, fixed before the runs | Result | Detail |
|---|---|---|
| same final state in every run of an architecture, on 1 and 6 threads | PASS |  |
| State machine: tick p99 of at most 4 ms on 6 threads | PASS | 0.81 ms |
| State machine: decisions p99 of at most 0.4 ms on 6 threads | PASS | 0.050 ms |
| Behavior tree: tick p99 of at most 4 ms on 6 threads | PASS | 0.84 ms |
| Behavior tree: decisions p99 of at most 0.4 ms on 6 threads | PASS | 0.054 ms |
| Utility: tick p99 of at most 4 ms on 6 threads | PASS | 0.89 ms |
| Utility: decisions p99 of at most 0.4 ms on 6 threads | PASS | 0.056 ms |
