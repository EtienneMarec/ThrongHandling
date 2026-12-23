# Measurement protocol

Every number in this repository comes from `python tools/run_all.py` and follows these rules.

## Machine state

- Release build, same compiler flags for every version (`cmake/ThrongCompilerFlags.cmake`).
- Laptop on AC power, Windows power mode "best performance". `run_all.py` refuses to run on battery.
- The bench process is pinned to the performance cores (highest efficiency class, mask recorded in
  `machine.json`). Left free, Windows ran it on an efficient core in most runs, 2.3× slower.
- Idle machine: `run_all.py` measures the whole-machine CPU load for 2 s before starting and refuses above 10 %.
  Other programs share the L3 cache and the memory bus with the bench; on a busy machine the p99 of a trivial
  loop rose to 4× its median (see the journal, 2026-12-20).
- Each result folder stores `machine.json`: CPU, power state, CPU load before measuring, git commit, date.

## What is timed

- Only `Simulation::step()`. Building the scenario, rendering, snapshots and fingerprints are outside the timed
  region.
- Clock: `std::chrono::steady_clock` (QueryPerformanceCounter on MSVC; 100 ns resolution on the reference
  machine).
- Timing runs compute the fingerprint of the final state only (`--hash-every 0`). Hashing between ticks walks the
  whole state and changes what is in the caches for the next tick. Determinism runs hash every tick and are not
  used for timing.

## Runs and statistics

- Warm-up: 120 unrecorded ticks, then 600 measured ticks (10 s of simulated time).
- 5 runs per point. Runs are interleaved: each run goes through every agent count (and later every version) in a
  rotated order, so a slow drift of the machine (heat, background work) spreads over all points.
- Statistics pool every measured tick of every run of a point. Percentiles use the nearest-rank method (rank
  `ceil(p/100 · n)`), in both `src/core/stats.cpp` and `tools/stats.py`. The spread of the per-run medians is
  reported too.
- City cost sweeps (steps 6d and 7): 300 measured ticks, 3 runs per point, more warm-up (stated in the reports).
- Disturbed points (steps 6d and 7, rule added on 2026-12-22 after a first sweep was spoiled by bursts): all runs of a
  point do the same work tick by tick, so a run whose p99 is above 1.5 times the median p99 of the runs, and by more than
  0.5 ms, was slowed down by something else. The whole point is then measured again, all its runs, at most 4 attempts.
  The report says how many points were, and names those still disturbed (last attempt kept). The rule can only remove
  slow bursts, so these p99 describe an undisturbed machine.
- Load checked around every run (step c3c, rule added on 2026-12-23 after a sweep that started idle was spoiled by
  programs started later): the whole-machine CPU load must be at most 10 % during the second before each run and the
  second after it. If it is not after, the run is done again. Only the load decides, never the times, so slow runs of an
  idle machine are kept. Points with a run that stands out by the rule above are named in the report, not measured again.
- Reported: median, p95, p99, maximum. The maximum is kept as information; it mostly measures the OS.

## A/B comparisons while optimizing

- `throng --headless --impl A --interleave B` steps one instance of each version on the same scenario in turn
  (A, B, A, B, ...) and reports the median of the per-pair ratio B/A, plus the final fingerprints of both.
- Both versions see the same machine conditions tick by tick, so a light background load (browser, editor)
  slows both alike and the ratio stays usable. It decides whether a change is kept; the absolute numbers of a
  version still come from the idle-machine sweep of `tools/run_all.py`.

## Budget

- 4 ms of wall time per tick for all AI layers.
- An agent count fits when its pooled p99 is at most 4 ms. The reported capacity is the largest measured count
  that fits, plus a crossing interpolated linearly in log-log space between the last point under the budget and
  the first point over it.
- Given for 1 thread and for 6 threads (from step 4 on).

## Scenario

- Constant density of 0.25 agents/m²: a square world of side `sqrt(N / 0.25)`.
- Same seed (1) for every version, so curves compare the same scenario.
