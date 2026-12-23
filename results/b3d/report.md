# Track B3d: what it costs that 10,000 people talk

Commit 501bb1b, 2026-12-23T01:55:28, 13th Gen Intel(R) Core(TM) i7-13650HX, CPU load before measuring 6.3 %. 10,000 people, seed 1, utility AI, levels of detail of results/b1e, 172,800 ticks from 6:00, median of 3 run(s). Talk: conversations, events, witnesses, memories and relations, with the 158 rules of data/talk_rules.txt.

| Whole day | Threads | Tick, median | Tick, p99 | Talk, median | Talk, p99 | Talk, longest tick | Worst hour, p99 of the talk |
|---|---:|---:|---:|---:|---:|---:|---:|
| Try every rule | 6 | 0.36 ms | 0.79 ms | 0.001 ms | 0.016 ms | 0.27 ms | 0.022 ms, from 21:00 |
| Bits, AVX2 | 6 | 0.41 ms | 0.89 ms | 0.001 ms | 0.014 ms | 0.32 ms | 0.022 ms, from 20:00 |
| Try every rule | 1 | 1.27 ms | 3.32 ms | 0.001 ms | 0.020 ms | 0.67 ms | 0.026 ms, from 20:00 |

The tick holds the talk. The worst hour was not in the criterion, which only says "p99": it is asked here too.

| Criterion, fixed before the runs | Result | Detail |
|---|---|---|
| same final state in every run, on 1 and 6 threads, with both ways to find a line | PASS |  |
| Try every rule: talk p99 of at most 0.4 ms on 6 threads, over the day and in the worst hour | PASS | 0.022 ms |
| Try every rule: tick p99 of at most 4 ms on 6 threads, talk included | PASS | 0.79 ms |
| Bits, AVX2: talk p99 of at most 0.4 ms on 6 threads, over the day and in the worst hour | PASS | 0.022 ms |
| Bits, AVX2: tick p99 of at most 4 ms on 6 threads, talk included | PASS | 0.89 ms |
