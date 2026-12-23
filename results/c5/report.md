# Track C5: passers-by who do not all search

10,000 people in the streets of the city, 0.05 per m2, 100 places, ORCA, no levels of detail; 18,000 ticks after 18,000, 5 seed(s). Counts, not times: valid on a busy machine. Commit a7aa7a1, 2026-12-23T08:37:35.

| Version | | Searches per person per minute | Fewer searches | Same places | Same trips | Given up | Together | Same bits |
|---|---|---:|---|---|---|---|---|---|
| astar | a search for each trip | 0.279 |  |  |  |  |  | PASS |
| groups | groups of 2 to 5 | 0.172 | FAIL | FAIL, 2.05 | PASS, 1.01 | PASS, +0.028 | PASS, 95.7% | PASS |
| followers | behind somebody for a while | 0.263 | FAIL | PASS, 1.25 | PASS, 1.00 | PASS, +0.001 | PASS | PASS |
| streets | a street at random | 0.000 | PASS | FAIL, 11.48 | PASS | PASS, +0.017 | PASS | PASS |
| fields | a flow field for each place | 0.000 | PASS | FAIL, 2.08 | PASS, 1.02 | PASS, -0.006 | PASS | PASS |
| cache | paths found before | 0.029 | PASS | PASS, 1.15 | PASS, 1.00 | PASS, +0.001 | PASS | PASS |
| hops | a table of crossroads | 0.000 | PASS | FAIL, 8.65 | FAIL, 1.11 | PASS, +0.016 | PASS | PASS |
| mixed | groups, followers and cache | 0.059 | PASS | FAIL, 2.04 | PASS, 1.01 | PASS, +0.019 | PASS, 96.1% | PASS |
| one-place | control: the same place | 2.107 |  | FAIL, as it must, 24.04 |  |  |  | PASS |

- Fewer searches than the first version: 2 times for groups, 1.3 for followers, 5 for the cache, none at all without a search; mixed is only compared.
- Same places: the map of where people are, against the first version. 1 is what separates two draws of its own trips in the same city; 1.5 is allowed. Worst seed.
- Same trips: meters walked over a straight line, within 10% of the first version. Given up: at most 0.05 more per person per minute. Worst seed.
- Together: at least 95% of the time within 5 m of the first one of the group, and followers on somebody's heels (0.8 m) less than 5% of the time.
- Nobody was ever in a wall: PASS, 0 times.

![Where people are](../figures/c5_where.png)

| Version | Cells searched per tick | Wait for a path, median, p99 | Trips per person per minute | Walked / straight line, median | Given up per person per minute | Tables and paths |
|---|---:|---:|---:|---:|---:|---:|
| astar | 5,497 | 0.00 s, 0.03 s | 0.260 | 1.13 | 0.020 | 18.5 MB |
| groups | 2,941 | 0.00 s, 0.02 s | 0.120 | 1.15 | 0.035 | 9.4 MB |
| followers | 4,935 | 0.00 s, 0.03 s | 0.242 | 1.14 | 0.019 | 18.2 MB |
| streets | 0 | 0.00 s, 0.00 s | 0.000 | 0.00 | 0.030 | 0.0 MB |
| fields | 0 | 0.00 s, 0.00 s | 0.255 | 1.16 | 0.008 | 20.1 MB |
| cache | 655 | 0.00 s, 0.02 s | 0.259 | 1.14 | 0.020 | 29.6 MB |
| hops | 0 | 0.00 s, 0.00 s | 0.230 | 1.26 | 0.028 | 0.1 MB |
| mixed | 912 | 0.00 s, 0.02 s | 0.111 | 1.15 | 0.033 | 18.1 MB |
| one-place | 20,000 | 7.45 s, 14.55 s | 0.071 | 1.16 | 1.929 | 20.0 MB |

40,000 people in a city four times larger, seed 1, with the same 20,000 cells searched per tick:

| Version | Searches per person per minute | Cells searched per tick | Waiting for a path at the end | Wait, median, p99 | Trips per person per minute | Tables and paths |
|---|---:|---:|---:|---:|---:|---:|
| astar | 0.193 | 20,000 | 23,332 | 81.3 s, 162.8 s | 0.071 | 123.3 MB |
| groups | 0.182 | 19,865 | 12,077 | 17.1 s, 78.8 s | 0.039 | 64.1 MB |
| followers | 0.180 | 20,000 | 20,141 | 67.8 s, 144.6 s | 0.084 | 122.3 MB |
| streets | 0.000 | 0 | 0 | 0.0 s, 0.0 s | 0.000 | 0.0 MB |
| fields | 0.000 | 0 | 0 | 0.0 s, 0.0 s | 0.112 | 80.1 MB |
| cache | 0.016 | 4,340 | 0 | 0.0 s, 0.1 s | 0.107 | 189.9 MB |
| hops | 0.000 | 0 | 0 | 0.0 s, 0.0 s | 0.096 | 1.6 MB |
| mixed | 0.083 | 7,058 | 0 | 0.0 s, 0.2 s | 0.045 | 111.5 MB |
