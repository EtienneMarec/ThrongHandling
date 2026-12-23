# Track C2: a day saved, 100,000 people

Commit f0b39a6, 2026-12-23T04:38:07, 13th Gen Intel(R) Core(TM) i7-13650HX, CPU load before measuring 4.4 %. 10 villages of 10,000 people, seed 1, one day from 4:00. Each save goes through a file into a new world, on another number of threads for half of them, which then lives until the end of the day. States are compared at each of the next 1,000 ticks, then every 10 minutes of the village. Times: median of 5, one thread; the file goes to the cache of the system, not necessarily to the disk.

| Saved | Threads before, after | Size | Maps | Per person, without the maps | Making the bytes | Writing the file | Reading it | Loading |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| night (5:00) | 6, 3 | 14.4 MB | 9.7 MB | 47 bytes | 24.8 ms | 4.8 ms | 22.2 ms | 18.4 ms |
| to work (8:00) | 6, 6 | 16.9 MB | 11.8 MB | 50 bytes | 34.7 ms | 6.0 ms | 22.0 ms | 23.2 ms |
| noon (12:00) | 6, 3 | 16.1 MB | 11.1 MB | 50 bytes | 34.3 ms | 5.2 ms | 19.6 ms | 22.9 ms |
| just before a change | 6, 6 | 16.5 MB | 11.8 MB | 47 bytes | 36.7 ms | 5.0 ms | 20.5 ms | 23.4 ms |
| just after a change | 6, 3 | 16.5 MB | 11.8 MB | 48 bytes | 37.9 ms | 5.1 ms | 19.2 ms | 22.5 ms |
| evening (19:00) | 6, 6 | 17.0 MB | 12.1 MB | 50 bytes | 40.4 ms | 6.4 ms | 19.7 ms | 23.7 ms |

| Criterion, fixed before the code | Result | Detail |
|---|---|---|
| the six moments were saved, one just before and one just after a village changes | PASS |  |
| the worlds that were loaded go on with the same bits, to the end of the day | PASS | 1,054 to 5,139 ticks compared |
| saving again right after loading gives the same bytes | PASS |  |
| saving does not change the world | PASS |  |
| at most 100 bytes per person, maps apart | PASS | 47 to 50 |
