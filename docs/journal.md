# Journal

What was tried, measured and kept or dropped, with the numbers. Newest last.

## 2026-12-20 — Step 0

### Viewer froze with vsync while covered by other windows (dropped vsync)
With `FLAG_VSYNC_HINT`, the viewer ran about 90 frames and then stopped advancing: the process stayed alive, no
new frame for 18 s, while its window was behind other windows. Without vsync and with `SetTargetFPS(60)`, 120
frames ran in 2 s and the screenshot was written. Kept: no vsync, 60 FPS cap. The viewer is not part of any
measurement, so the cap has no effect on results.

### Tick-time jitter came from a busy machine, not from core migration
First quick sweep of the drift placeholder (1 thread, 256,000 agents, 4 MB of state): median 0.85 ms but p99
3.3–4.3 ms, while the work is identical at every tick. At 16,000 agents (256 KB, fits in L2) the p99 was only
1.4× the median.

- Hypothesis 1, Windows moving the thread between performance and efficient cores: pinned the process with
  `ProcessorAffinity` (1,200 ticks, 2 runs each).

  | Affinity | Median | p95 | p99 |
  |---|---|---|---|
  | free | 0.78–0.79 ms | 1.9–2.2 ms | 2.8–3.5 ms |
  | logical CPU 2 (P-core) | 0.76–0.77 ms | 2.3–2.8 ms | 3.9–4.4 ms |
  | logical CPU 14 (E-core) | 1.00–1.18 ms | 3.8–4.5 ms | 6.5–7.8 ms |

  Pinning to a P-core did not remove the spikes: rejected as the main cause. An E-core is about 1.3–1.5× slower
  at the median, which matters for step 4.
- Per-tick series: slow ticks (> 1.5 ms) are scattered (254 of 1,200, longest run 12 ticks), with no trend
  over time, so neither heating nor a slow drift.
- Hypothesis 2, other programs: another project's long computation was using about 68 % of the whole machine
  (whole-machine CPU load 89–92 %). These programs share the L3 cache and the memory bus with the bench. This
  matches: the jitter only shows when the state leaves L2.

Kept: `run_all.py` measures the CPU load before measuring and refuses above 10 % unless `--allow-busy`, and
results produced with that flag are marked "not a result". Still to do: redo the sweep on an idle machine and
check that the p99/median ratio drops.

### Unpinned runs landed on efficient cores (bench now pinned to performance cores)
With the other project's computation paused (whole-machine load down to about 15 %), the first full sweep was
still unreliable in a new way: the median changed by 2× from one run to the next (1.1 vs 2.4 µs at 1,000 agents,
323 vs 706 µs at 256,000). Eight runs per configuration, median / p99 in µs:

| Agents | Free | Pinned to P-cores (0–11) | Pinned to E-cores (12–19) |
|---|---|---|---|
| 4,000 | median 4.6–10.9, p99 17–24 | median 4.1–4.6, p99 4.5–15 | median 9.5–11.3, p99 10–15 |
| 256,000 | median 346–725, p99 1,040–1,342 | median 316–354, p99 683–1,418 | median 693–760, p99 1,011–1,850 |

Left free, Windows ran the bench on an efficient core in 6 runs out of 8 at 4,000 agents and in 7 out of 8 at
256,000. An E-core is about 2.3× slower on this loop. Kept: `run_all.py` pins the bench process to the CPUs of the
highest efficiency class, read from `GetSystemCpuSetInformation` (mask `0xfff` on the reference machine), and
records the mask in `machine.json`. The code lives in `tools/`, not in the simulation.

Pinned sweep, still on a machine at 14–20 % load (not a result): run medians are tight from 256,000 agents up
(322–340 µs), but one run out of five at 4,000 and 16,000 agents was still about 2× slower, and p95 stays near
2× the median. Probable cause, not verified: another process spinning on a P-core, whose hyperthread sibling the
bench sometimes shares. To check on an idle machine. For step 4 (6 threads on 12 P-core logical CPUs), the choice
between one thread per physical core and using both siblings will need its own measurement.

### First valid step 0 sweep (idle machine, pinned to P-cores)
After closing the browser (one tab used about 0.8 core), the whole-machine load was 7–10 % and `run_all.py`
accepted to measure (`results/step0/report.md`, commit 0704392). 1 thread, 5 runs × 600 ticks per point.

| Agents | State size | Median | p99 | p99 / median | Run medians | ns per agent |
|---|---|---|---|---|---|---|
| 16,000 | 256 KB | 17.8 µs | 24.7 µs | 1.39 | 15.3–18.8 µs | 1.11 |
| 256,000 | 4 MB | 303 µs | 388 µs | 1.28 | 293–306 µs | 1.19 |
| 1,024,000 | 16 MB | 1.24 ms | 1.82 ms | 1.47 | 1.20–1.27 ms | 1.21 |
| 4,096,000 | 64 MB | 5.79 ms | 7.70 ms | 1.33 | 5.58–6.11 ms | 1.41 |

- The p99 at 256,000 agents went from 3.3–4.3 ms (busy machine, unpinned) to 0.39 ms. Run medians now agree
  within about 10 % from 64,000 agents up; one run out of five is no longer 2× slower, which fits the hyperthread
  sibling hypothesis without proving it.
- Cost per agent steps up when the state leaves a cache level: about 1.0 ns while it fits in L2, 1.2 ns in L3
  (16 MB still fits the 24 MB L3), 1.4 ns at 64 MB, served from RAM. The loop is a trivial stream; real behaviors
  will be dominated by neighbor queries, not by this.
- Final fingerprints are identical to those of the earlier runs on the busy, unpinned machine: timing conditions
  do not leak into the state.
- The drift placeholder fits up to 1,024,000 agents within 4 ms at p99 (crossing near 2.2 million). It does no AI
  work: this only shows the floor of the pipeline.

## 2026-12-20 — Step 1

### The viewer stall was not caused by vsync (correction of the step 0 entry)
The stall came back without vsync, with the drift placeholder too: while the window sits behind other windows,
`EndDrawing` (buffer swap and event polling) starts taking 100–230 ms per frame after 150–200 frames, then stops
returning. It happened in 2 runs out of 3 and never with the window in front. The step 0 run that "fixed" it with
no vsync was a lucky short run (120 frames). Kept: no vsync and a 60 FPS cap (harmless), plus `--start-tick T`,
which simulates T ticks before opening the window, so that scripted screenshots need few frames. The viewer is
never timed, so this does not touch any result.

### Naive baseline: design choices, and first numbers on a busy machine
Behaviors (Reynolds, GDC 1999): arrive at a goal drawn within 20 m, wander (a unit vector jittered each tick, no
trigonometry), separation as the sum of (p_i − p_j) / d² over neighbors closer than 2 m. All of it lives in
`src/sim/common/steering.h`, which every later version must call in the same order; a reference fingerprint test
(500 agents, 300 ticks) pins the behavior, and Debug and Release give the same value.

- Goals first clamped to the world: agents lined up along the walls (visible in the viewer at 1,500 agents after
  10 s). Kept: goals that leave the world are mirrored back inside.
- O(n²) makes large counts slow (0.4 s per tick at 12,800 agents). Kept: `run_all.py` lowers the measured tick
  count as 1/n² above 1,600 agents (at least 20), by a fixed rule rather than a time limit, so every machine runs
  the same ticks and reaches the same final fingerprint.

Quick runs on a busy machine (load about 90 %, not a result): about 2 ns per tested pair, median 1.27 ms at 800
agents and 23.5 ms at 3,200. The median crosses 4 ms near 1,400 agents; the p99 crossed near 760 on that busy
machine. To be redone on an idle machine with the other steps.

## 2026-12-20 — Step 2

### Uniform grid, same objects: design choices
Only the neighbor search changes; agents are still heap objects behind a virtual `update()`, so the gain is the
search alone (contiguous data is step 3).

- Grid rebuilt every tick by a counting sort (count, prefix sum, scatter in index order), inside the timed step.
  No hash map, no allocation once warm, and a stable order inside each cell.
- Cells at least 2 m × 1.001 wide. The 0.1 % margin covers float rounding of p / cell size near a border, so the
  3×3 block always holds every neighbor closer than 2 m (tested on 2,000 random points).
- The 9 cells come in row order, so neighbor ids are not sorted across cells. Kept: each agent keeps its
  (id, term) pairs, sorts them by id (insertion sort, about 3 terms), then adds them as the naive version does.
  The state is bit-identical to naive at every tick (compare mode, 2,000 agents, 1,000 ticks) and the reference
  fingerprint test passes unchanged.
- About 10 candidates tested per agent per tick at 0.25 agents/m², against n for the naive version.
- Figure bug: the median line used the same orange as the grid series, so p99 and median looked the same. Kept:
  both lines in the version's color, median dashed.

Quick runs on a busy machine (not a result): median 0.27 ms at 1,000 agents, 10 ms at 16,000, 0.78 s at 256,000.
The work per agent is flat (about 10 tests) but the time per agent grows from 0.27 µs to 3 µs: candidates are
reached through pointers to objects scattered in memory, and from about 100,000 agents those objects no longer fit
in the 24 MB L3. To be confirmed on an idle machine; this is what step 3 (contiguous arrays sorted by cell) attacks.

## 2026-12-20 — Step 3

### Structure of arrays sorted by cell: design choices
- One array per field (position, velocity, goal, wander, id) instead of one 80-byte heap object per agent, and
  no virtual call. The id travels with the data: it orders the neighbor sum and keys the random streams.
- Re-sorted every tick, not every k ticks: after the counting sort, every field is copied into cell order
  (5 streaming passes, 36 bytes per agent). A periodic sort would save those copies but let the cells drift
  apart in memory; the copies are linear and cheap next to the neighbor loop, so the simpler option was kept.
  The update writes the next state at the same slot, so the arrays end each tick already in cell order.
- The cells of one row of the 3×3 block are consecutive in cell order, so an agent reads 3 contiguous runs of
  positions instead of 9 cells reached through pointers (`UniformGrid::forEachNearbyRow`).
- The id-ordered sum moved to `sim/common/neighbor_sum.h`, shared by grid and SoA, so both run the same code.
  SoA is identical to naive at every tick (2,000 agents, 1,000 ticks) and to grid (20,000 agents, 300 ticks), and
  tests exactly the same candidates as grid.

### Memory explanation
The footprint is about the same in both versions (about 80 bytes per agent). The difference is the access
pattern: in step 2, each of the ~10 candidates of an agent is a pointer to an object anywhere in the heap, one
cache line each, and a miss once the objects outgrow the caches. In step 3 the candidates are three short runs of
8-byte positions, mostly the same runs as for the previous agent in the array, so they are already in cache.

Quick runs on a busy machine (not a result), median per agent per tick:

| Agents | grid | soa |
|---:|---:|---:|
| 1,000 | 0.27 µs | 0.20 µs |
| 16,000 | 0.63 µs | 0.25 µs |
| 256,000 | 3.0 µs | 0.32 µs |

The SoA cost per agent stays nearly flat while the grid cost grows tenfold, which fits the explanation. The
p99 still crosses 4 ms at about 5,000 agents on that busy machine. The 100,000-agent target on one thread needs
about 40 ns per agent: the idle-machine measurement comes first, then a profile of where the 200–300 ns go
(integrate, random streams, the sort of the terms) before step 4 adds threads.

### Profile of the SoA tick (where the time goes)
No sampling profiler usable from the command line here (the Visual Studio collector writes a `.diagsession` read
in the IDE; WPR needs admin rights and WPA). Kept: an instrumented profile in the bench, `--phases`, that runs the
same computation split into one pass per phase (same state as `step()`, tested) and alternates fused and split
ticks. Two probes time parts of a phase alone. It is part of `run_all.py` step 3 (`results/step3/phases.csv`).

Busy machine (88 % load, pinned to the P-cores; not a result), ns per agent per tick and share of the split tick:

| Phase | 16,000 agents | 256,000 agents |
|---|---:|---:|
| fused tick (real `step()`) | 263 | 317 |
| sort (counting sort) | 10 (4 %) | 14 (4 %) |
| gather (copy into cell order) | 14 (5 %) | 29–35 (8–11 %) |
| search (distance tests, terms kept) | 128–137 (44–47 %) | 157–168 (44–51 %) |
| — of which distance tests alone (probe) | 73 (25 %) | 78–88 (25 %) |
| sum (sort of the terms by id, then add) | 31 (11 %) | 42–46 (12 %) |
| integrate | 71–74 (25 %) | 66–96 (21–27 %) |
| — of which the 2 wander draws (probe) | 8 (3 %) | 9 (2 %) |

- The neighbor search is half of the tick, and it is not memory: about 7 ns per candidate for the distance test
  alone, then as much again to keep the terms. With about 1 agent per cell, an agent visits 3 rows of about 3
  candidates each: short loops whose exits are hard to predict, and an in-range test that is true about one time
  in three, so a branch that is hard to predict too.
- integrate is a quarter: 3 to 4 square roots and as many divisions per agent, scalar. The random draws are not
  the problem (3 %).
- Sort, gather and the id sort of the terms together are about 20 %.
- Consequence for the target (100,000 agents on 1 thread needs about 40 ns per agent): no single phase is enough;
  both the search and integrate must get several times cheaper (branch-free search, work over several agents at
  once). These are changes of 10–30 % each, too small to measure at 88 % load with a busy hyperthread sibling:
  the next decisions need the idle-machine numbers.

## 2026-12-21 — Idle-machine batch (steps 0–3)

### First valid results for steps 1–3
`python tools/run_all.py`, whole-machine load 9.3 % before measuring (the 10 % gate refused five starts at
10–22 % a few minutes after a reboot), AC power, pinned to the P-cores, commit c64769d. All determinism checks
passed. 1 thread, p99 under 4 ms:

| Version | Largest measured count under budget | Interpolated crossing | Median ns per agent per tick |
|---|---:|---:|---|
| naive (step 1) | 800 | 1,575 | grows as n (147 at 100 agents) |
| grid (step 2) | 16,000 | 20,223 | 139 at 1,000, 168 at 16,000, 302 at 256,000, 492 at 1,024,000 |
| soa (step 3) | 16,000 | 32,479 | 107 at 1,000, 108 at 16,000, 110 at 256,000, 123 at 1,024,000 |

- The naive crossing moved from about 1,400 (busy machine) to 1,575: the target fixed after step 1 (100,000
  agents on 1 thread, 400,000 on 6) is kept.
- The grid cost per agent grows 3.5x from 1,000 to 1,024,000 agents; the SoA cost grows 15 %. The memory
  explanation of step 3 holds on the idle machine.
- p99 / median stays close to 1.1 for SoA up to 64,000 agents (7.59 ms / 6.97 ms).
- Distance to the target: about 37 ns per agent median (so that the p99 stays under 4 ms at 100,000 agents)
  against 108 ns now, a factor of about 3 on one thread.

### Phase profile on the idle machine
The busy-machine shares of the previous entry were close but not exact. Idle, ns per agent per tick (share of
the split tick), 16,000 / 256,000 agents:

| Phase | 16,000 agents | 256,000 agents |
|---|---:|---:|
| fused tick (real `step()`) | 109 | 113 |
| sort | 4 (3 %) | 4 (3 %) |
| gather | 2 (2 %) | 4 (3 %) |
| search | 68 (58 %) | 66 (56 %) |
| — of which distance tests alone (probe) | 34 (29 %) | 33 (28 %) |
| sum | 15 (13 %) | 15 (13 %) |
| integrate | 28 (24 %) | 28 (24 %) |
| — of which the 2 wander draws (probe) | 3 (3 %) | 3 (3 %) |

- The search is more than half of the tick (not half): about 3.4 ns per candidate for the distance test alone
  (about 10 candidates per agent), then as much again to keep the terms. The busy machine had doubled both.
- To reach about 37 ns: the search must go from 66 to about 20, integrate from 28 to about 10, and the sum
  from 15 to a few. No single phase is enough, as expected.

## 2026-12-21 — Step 3b: the structure of arrays on one thread, AVX2

### Method
A new version, `simd` (`src/sim/simd/`), leaves `soa` as the step 3 reference so that both run in one binary.
Every change was measured with `--interleave` (soa and simd stepped in turn on the same scenario, median of the
per-tick ratio simd/soa), on a machine in light use: the ratio holds, the absolute times do not. Every kept
change is bit-identical to naive at every tick (tests at 0.25, 0.7 and 3 agents/m²). Costs of parts were found
by timing-only builds with a part removed (wrong state, never committed).

### Changes, in order, with their A/B ratio simd/soa (16,000 / 256,000 agents)

| Change | Ratio | ns/agent at 16,000 (soa ≈ 108) |
|---|---|---:|
| x and y in separate arrays; distance tests on 8 candidates of a row at once, kept lanes packed through a permutation table and appended to memory; insertion sort by id; integrate on 8 agents at once (blends instead of branches, scalar random draws and new goals) | 0.499 / 0.522 | 52 |
| — of which the search alone (same build with the scalar integrate) | 0.703 | 77 |
| Terms kept in registers instead of memory, put in id order by a sorting network on (id << 3 \| lane) keys (Batcher, 19 comparators, 6 layers, checked on every 0-1 input); more than 8 terms: scalar path | 0.450 / 0.467 | 48 |
| Row loop written out: one pass of 8 per row whatever its length, a loop only for longer rows (lambda of `forEachNearbyRow` gone too; the two were not measured apart) | 0.399 / 0.420 | 43 |
| The sums of 8 agents at once: 8×8 transpose, then 8 vector adds (each lane still adds in id order; +0.0f padding is exact because the sum is never -0.0f) | 0.368 / 0.388 | 40 |
| Grid cell of the new position computed in integrate (8 at once), so the counting sort and the row lookup no longer convert floats | 0.319 / 0.343 | 34 |
| Wander draws vectorized: splitmix64 on 4 lanes with a 64-bit multiply built from three 32-bit ones; the (seed, agent, tick) hash shared by both draws | 0.309 / 0.328 | 34 |

At 100,000 agents the last version runs at 0.322 of soa: about 35 ns per agent on an idle machine if soa stays
at its idle 108–110 ns. That is the 1-thread target (about 37 ns); the idle sweep of step 3b decides it.

### Tried and dropped
- One fused copy of the 10 arrays into cell order instead of 10 passes: slower (0.317 / 0.337 against 0.309 /
  0.328). Ten streams read and ten written at once do worse than one stream pair at a time.
- The division of the separation term costs nothing measurable (0.395 without it, 0.398 with it): the search is
  bound by its dependency chains (row bounds → loads → mask → packing → sort network), not by arithmetic.

### Where the time goes now (timing-only builds, 16,000 agents)
Counting sort about 4.5 ns per agent, copy into cell order 2.5 ns (5 ns at 256,000), the update loop the rest:
the row passes are the largest part. Lane use is low: about 9.6 candidates per agent spread over 3 passes of 8
lanes. Ideas not tried yet: agents of one cell share their rows; the pair term is exactly antisymmetric
(term(j, i) = -term(i, j) in IEEE arithmetic), so half of the distance tests could serve two agents.

## 2026-12-21 — Step 3b on an idle machine

`python tools/run_all.py --steps 3b`, load before measuring 7.2 %, commit 5193c45, 5 runs per point, all checks
passed. simd: 1,000 agents 33 µs median; 16,000: 521 µs (32.5 ns/agent); 64,000: 2.13 ms / p99 2.39 ms;
**100,000: 3.31 ms median, 3.73 ms p99**; 128,000: 4.30 / 4.82 ms; 1,024,000: 38.8 ms (37.9 ns/agent). Interpolated
p99 crossing: 106,872 agents. Interleaved against soa: 0.301 at 16,000, 0.323 at 100,000, 0.326 at 256,000 (soa
110–112 ns/agent in the same runs). The 1-thread target (100,000 agents, p99 ≤ 4 ms) is met, with about 7 % margin.

## 2026-12-21 — Step 5: obstacles and path-finding (code done, idle measurement pending)

### What was built
- A city on a 1 m grid (`src/sim/nav/city.cpp`): streets 6 cells wide, blocks of 30, one block in five left open
  as a square, buildings with doors. Walkable cells next to a wall cost 10 more to enter.
- A* (integer costs 10 / 14 plus the extra cost of the entered cell, octile heuristic, no corner cutting), flow
  fields (Dijkstra from the destination) and HPA* (clusters of 16, stored intra-cluster paths). All three are sliced
  by a budget of work units, never by time, and checked against a plain Dijkstra in the tests.
- `city-astar`, `city-hpa`, `city-flow`: the agents of steps 1–3 walk to one of 1, 10 or 100 places; A* and HPA*
  share a first-in first-out request queue with 20,000 work units per tick; flow fields are built in destination
  order with the same budget. Scalar and single-threaded: the reference of this layer.
- `throng --headless --nav-bench`: times single requests without agents, and `run_all.py --steps 5`.

### Agents that stopped (diagnosed with temporary tests, then removed)
Each cause found, in order, with what fixed it:
1. Agents orbiting a waypoint they could not quite reach. Fix: also advance when the agent is closer to the next
   waypoint than the current waypoint is.
2. The progress check counted the time spent waiting for a route. Fix: measure progress from the moment the
   route is served.
3. Optimal paths hug the walls, so agents slid onto the same line and blocked each other head-on. Fix: the extra
   cost of 10 next to walls.
4. Head-on deadlocks in streets. Fix: the head-on part of the separation is turned to the right.
5. A* agents pushed off their path by the crowd aimed at a waypoint behind a wall. Fix: line-of-sight check
   (grid traversal); if blocked, resync to the farthest visible path cell among waypoints [-2, +6], else replan.
6. Destinations drawn inside buildings. Fix: destinations are street cells only.
7. Agents arriving at a place piled up around it. Fix: an agent that arrives enters the place and comes back as a
   new walker on a random walkable cell (sources and sinks).
8. Agents walking cell center to cell center zig-zagged and met at the same cell centers. Fix: aim at the farthest
   waypoint in sight within 5 m (one waypoint further per tick). At 5,000 agents, 10 places, 30 s after 20 s of
   warm-up: A* 2,469 routes given up and 307 arrivals before, 694 and 638 after; HPA* 2,777 / 271 before,
   728 / 631 after. Flow fields (no waypoints) stay at 616 / 536.

What is left is crowding in doors and narrow places: at 20,000 agents a route is still given up about as often
as one ends. Local avoidance (step 6) is the tool for that; step 5 reports it as "given up per agent per minute".

### HPA*: where the transitions sit
With one transition in the middle of each entrance, HPA* paths were 10 % longer than optimal on average
(ratio 1.10, test bound 1.06). Two transitions, one cell in from each end, for entrances of 6 cells or more:
1.026 / 1.027 / 1.028 for clusters of 8 / 16 / 32, at a cost of more abstract edges.

### Indicative costs (busy machine, not results)
One request on the 400,000-agent city (1,265 m): A* median 14.3 ms (83,000 expansions), HPA* 0.87 ms (5,200 work
units, graph built once in 688 ms), one flow field 115 ms (1.47 million cells). At 20,000 agents and 100 places
A* cannot keep up with 20,000 expansions per tick: 15,790 requests waiting, median wait 749 ticks; HPA* serves
every route within a tick. The tick at 20,000 agents was 5–8 ms on that machine: the steering is the scalar
version, so this layer's agent count will be set with the step 4 threads.

## 2026-12-21 — Step 4: the simd version on several threads (idle machine)

### What was built
A tick is three phases with a barrier between them, each split into tasks that the threads claim from a shared
counter (`src/sim/common/job_system.h`, fork-join, written for this): the counting sort of the grid (agents
spread to bands of rows, then each band sorted by cell), the copy into cell order, and the update (chunks of
1,024 slots). Each agent is computed by one thread with the 1-thread code and writes only its own slots, so the
state is the same bits whatever the thread count. `--threads 1` keeps the serial path of step 3b (no job system).

### Results
`python tools/run_all.py --steps 4,5`, load before measuring 7.1 %, commit c3475d2, 5 runs per point. All
determinism checks passed: identical to 1 thread every tick on 2, 6, 14 and 20 threads, and identical to naive on
6 threads. Interpolated p99 crossing of the 4 ms budget, and speedup of the median at 400,000 agents:

| Threads | CPUs | Agents with p99 ≤ 4 ms | Speedup at 400,000 | Efficiency |
|---:|---|---:|---:|---:|
| 1 | one P-core | 90,002 | 1.00 | 100 % |
| 2 | P-cores | 167,318 | 1.75 | 87 % |
| 4 | P-cores | 290,024 | 3.12 | 78 % |
| 6 | the 6 P-cores | 333,684 | 4.35 | 73 % |
| 8 | 6 P + 2 E | 296,788 | 4.15 | 52 % |
| 12 | the 6 P-cores, both hyperthreads | 355,856 | 4.80 | 40 % |
| 14 | 6 P + 8 E | 397,508 | 5.23 | 37 % |
| 20 | every logical CPU | 410,364 | 4.98 | 25 % |

- **The 6-thread target is not met**: 333,684 agents, 83 % of 400,000. At 400,000 agents the median fits
  (3.51 ms) but the p99 does not (4.72 ms). The p99 / median ratio on 6 threads is 2.6 at 50,000 agents
  (0.40 / 1.04 ms), 1.4 at 100,000 and 1.3 at 400,000, against about 1.2 on 1 thread: the spikes come with the
  threads (barrier waits, a thread descheduled for a moment), not with the work. Not diagnosed yet.
- Two E-cores on top of the six P-cores lower the capacity (8 threads: 296,788). Probable cause, not verified:
  each phase ends with a barrier, and the last chunks taken by the slower cores delay everyone.
- Using both hyperthreads of the P-cores (12 threads) gains 7 % over 6 threads; every logical CPU (20) reaches
  410,364, but the budget rule counts 6 threads, the others being left to the rest of a game.

### The 1-thread number moved with the machine's heat
The same serial code gave 106,872 agents at step 3b (100,000 agents: 3.31 ms median, 3.73 ms p99) and 90,002
here (100,000 agents: 3.65 / 4.49 ms). In this sweep the 1-thread runs alternate with 20-thread runs. Check right
after the batch, 100,000 agents, 600 ticks, 3 runs each: after 20 s of rest 3.34–3.56 ms median, p99 4.01–4.21 ms;
right after 30 s of 20-thread load 3.58–3.66 ms, p99 4.18–4.33 ms. Heat costs about 5 % on the median, and a
machine warm from a long batch is slower again than the cool one of step 3b. So the 1-thread target (100,000)
holds on a cool machine with about 7 % margin and fails on a warm one: it is at the edge, not comfortably met.

## 2026-12-21 — Step 5 on an idle machine

Same batch (load 7.1 %, commit c3475d2), all checks passed (determinism of the three city versions, valid paths,
every start reaches its goal, same final fingerprint in every run).

- **Cost of one request** (median, 1,265 m city, the 400,000-agent size): A* 9.5 ms (58,951 expansions, p99
  66 ms), HPA* 0.53 ms (3,242 work units, p99 4.1 ms, abstract graph built once in 706 ms), one flow field
  118 ms (1.47 million cells, shared by every agent going to that destination). The busy-machine figures of the
  previous entry were 50 % too high for A* (14.3 ms) and 65 % for HPA* (0.87 ms), right for flow fields. Time per work unit grows with the city
  (A* 132 → 167 ns, flow field 65 → 82 ns): the open lists and cost arrays leave the caches.
- **HPA* cluster size** (800 m): 8 cells 0.62 ms, 16 cells 0.23 ms, 32 cells 0.19 ms median with a better p99
  (0.87 vs 1.9 ms) but a setup of 396 ms instead of 271 ms. 16 is kept; 32 is worth a look if setup time is free.
- **The service keeps up or not.** With 20,000 agents and 20,000 work units per tick, A* never catches up after
  the start: steady waits of 34–40 s at the median and a backlog of 4,670–6,548 requests for 10 and 100
  destinations. HPA* serves every route within one tick in steady state with about 1,700–2,300 units per tick,
  about a tenth of the budget. Flow fields cost nothing in steady state once built.
- **Cold start, everyone asks at tick 0** (20,000 agents): p99 wait 29.8 s with A* (still 7,000–11,500 waiting
  after 30 s), 9.6–9.9 s with HPA*, and with flow fields 0.05 s for 1 destination, 0.62 s for 10, 6.1 s for 100:
  a field per destination is cheap when destinations are few and expensive when they are many.
- **Tick time** (steering scalar, 1 thread, path work included): 5,000 agents 1.15–1.90 ms; 20,000 agents
  5.2–8.1 ms, over the budget. The steering of this layer is the scalar reference, not the simd one, so these are
  not capacity numbers: moving the city onto the simd and threaded steering is what sets this layer's count.
- Given up (less than 1 m of progress in 5 s): 0.09–0.62 per agent per minute at 20,000 agents, several times the
  arrivals (0.02–0.08 per agent per minute in the cold-start runs). Crowding in doors, the subject of step 6.

## 2026-12-21 — The p99 spikes on 6 threads: diagnosis and fix (busy machine, not results)

`python tools/thread_trace.py` records what each thread does in each phase (`--thread-trace`) and splits the time
that slow ticks (over 1.25 × the median) lose by cause. The machine was busy (22–46 % load, other programs running), so
only causes and side-by-side comparisons count here; the idle sweep of step 4 has to be run again.

### What the step 4 ticks already said
Few spikes on 4 threads, clusters of them on 6, each adding about 0.7–1 ms at 50,000 as at 400,000 agents: a
fixed delay, not work.

### Cause
- At 50,000 agents, 70 % of the lost time was a barrier waiting for a thread that had **no task to run** (63 % at
  100,000, 32 % at 400,000), 29 % a thread held up inside a task.
- Two of our threads were on the same CPU in 74 % of the slow ticks and 1 % of the others (50,000 agents). In 94 %
  of the barriers held more than 100 us by an idle thread, that thread started on a CPU another of our threads was
  using. Median wait 161 us; four phases per tick make about 0.65 ms, the size of the spikes.
- So: the OS wakes a worker on the CPU of another one; that one finishes, then spins without giving the CPU back,
  while the barrier waits for the worker that cannot run.

### Fix
A: the barrier waits only for the workers that entered the phase; a late one finds it closed. B: a spinning thread
yields its CPU every 64 pauses. Four builds in rotation, 7 runs per point, load 46 % before and 34 % after, same
fingerprints; median / p99 in us:

| Agents | Before | A only | B only | A and B |
|---:|---:|---:|---:|---:|
| 50,000 | 486 / 1,378 | 495 / 1,351 | 496 / 936 | 506 / 933 |
| 100,000 | 930 / 2,110 | 995 / 1,856 | 997 / 1,922 | 953 / 1,527 |
| 400,000 | 4,707 / 7,566 | 4,808 / 8,576 | 4,720 / 8,171 | 4,738 / 6,766 |

A and B are kept: p99 32 %, 28 % and 11 % lower. The medians are 1–4 % higher, which this load cannot tell from
noise: to check on an idle machine. With the fix, waiting for a thread without work falls to 1–2 % of the lost time;
what is left is mostly threads held up inside a task (55–77 %), as expected when other programs take the CPUs.

## 2026-12-21 — The city on the simd arrays and the job system (built; not measured on an idle machine)

### What was built
`city-astar-simd`, `city-hpa-simd` and `city-flow-simd` (`src/sim/city/city_simd.h`): agents in cell order, separation
and forces 8 at a time, the update split over threads. Following a route stays scalar. The rules (destinations, path
service, walls) moved to `route_service.h` and the AVX2 separation to `separation8.h`: the reference and the fast
version call the same code. An agent that asks for a route in the parallel update leaves an event; the events are
applied on one thread, lost agents first, then by ascending id, which is the order of the reference's queue.

### Checks
Same fingerprint every tick, and same path statistics (requests, work, waits, arrivals, give-ups), as the scalar city:
3 methods, 3 crowds (sparse, 1.5/m² with the scalar separation path, 5 agents), 1, 2 and 6 threads, 700 ticks. The
split itself left the scalar city unchanged: same fingerprints and statistics as the build before it, 9 runs of 1,500
ticks.

### Indicative costs (load 50 % before the runs, not results)
`--interleave`, 10 destinations, 300 warm-up ticks, 200 pairs, median tick in ms:

| Method | Agents | Scalar | simd, 1 thread | Scalar (second run) | simd, 6 threads |
|---|---:|---:|---:|---:|---:|
| Flow field | 5,000 | 1.24 | 0.29 | 1.29 | 0.13 |
| Flow field | 20,000 | 5.82 | 1.70 | 5.79 | 0.46 |
| HPA* | 5,000 | 1.69 | 0.95 | 1.60 | 0.25 |
| HPA* | 20,000 | 9.78 | 8.22 | 8.43 | 3.66 |
| A* | 5,000 | 1.73 | 1.05 | 1.92 | 0.30 |
| A* | 20,000 | 7.58 | 5.35 | 7.17 | 4.03 |

- At 20,000 agents A* and HPA* are still serving the cold start after 300 ticks: a full path budget per tick, on one
  thread, which threads on the steering cannot reduce. The next limit of this layer is there.
- At 5,000 agents on 1 thread HPA* costs 0.66 ms more than flow fields: path work and walking the path (several lines
  of sight per agent and per tick), not told apart yet.

`python tools/run_all.py --steps 5b` gives the agent counts on 1 and 6 threads; it waits for an idle machine.

## 2026-12-21 — Step 6a: scenes and metrics, separation measured

Four fixed scenes (`src/sim/avoid/scene.h`): two groups crossing in a corridor, a 2 m door one way and both ways, a
circle. Agents are disks of radius 0.25 m, which the separation does not know. The metrics depend on the seed only, so
they hold on a busy machine; the cost per agent waits for an idle one. Full table: `results/step6/report.md`, 5 seeds,
120 s at most.

- **Separation does not keep bodies apart in a crowd.** One way through the door, an agent overlaps 0.41 others at any
  time on average, and the overlaps reach 50 cm: two agents at the same point. The push grows as 1/d but the force is
  capped at 3 m/s², so a crowd that pushes from behind wins. The screenshots show the pile-ups along the walls, which
  stop an agent's center, not its body.
- **The circle is easy** (0.0001 overlap per agent, travel 1.43 times the shortest): keeping right turns the whole
  crowd the same way.
- **The door lets 3.0 agents per second through one way, 2.8 both ways.** Agents pass by overlapping, so an avoidance
  that forbids it may well let fewer through: the flow must be read next to the overlaps.
- **"Stuck" also counts queueing.** Less than 1 m in 5 s holds for 31 % of the agents one way, where nobody is blocked,
  and 39 % both ways. The difference between the two doors, and the share that finishes, say more than the number alone.
- At 3 agents per second, 300 agents need about 100 s for the door: "95 % finished in 120 s" leaves a method little room to be
  slower than separation.

## 2026-12-21 — Step 6b: ORCA

`avoid-orca` (`src/sim/avoid/orca.h`), written from the paper: one half-plane per neighbor (10 nearest, 2 s horizon) and
per wall face or corner nearby (0.5 s), then a 2D linear program; without a solution, the velocity with the smallest
worst violation, walls kept if possible. The agent follows the result within the acceleration limit of the other
methods, 3 m/s².

### Exact checks (tests/test_orca.cpp)
The program matches an exhaustive search on a 1 cm/s grid, 600 random cases, about a third without a solution. Two agents that
each do the least their half-plane asks never touch within the horizon. A flat wall does not slow an agent walking
along it: the corners between two wall cells in line must be ignored.

### Results (5 seeds, `results/step6/report.md`; cost to be measured on an idle machine)
- **Bodies stay apart**: overlap depth p99 of 0.3–1.9 cm (median seed) against 7–49 cm with separation. It is not zero:
  the acceleration limit delays the answer, and in the crowds 20–50 % of the agent-ticks have no allowed velocity. The
  deepest overlap is still 37 cm, in the middle of the circle.
- **One way through the door ORCA is faster**: 5.4 agents per second against 3.0. The guess of step 6a (fewer, because
  they cannot overlap) was wrong.
- **Both ways it jams**: 53 % finished in 120 s against 96 %, 92 % of the agents stuck at least once against 39 %. The
  criterion (half as many stuck as separation) **fails**. Each crowd forms an arch on its side and nobody gives way:
  ORCA has no notion of lanes or priority. Separation passes only because its agents walk through each other.
- The two other criteria pass on every seed: depth p99 under 5 cm, and 95 % finished in the other three scenes.

### Parameters tried (3 seeds, busy machine, four runs at once: the ns only compare)

| Variant | Both ways: finished | Circle: travel p50 | Crossing: ns per agent per tick |
|---|---:|---:|---:|
| neighbors within 6.5 m | 68 % | 1.57 | 3,112 |
| within 4 m (kept) | 62 % | 1.57 | 2,141 |
| within 3 m | 84 % | 1.57 | 1,791 |
| horizon 1 s, within 3.5 m | 36 % | 1.83 | 1,809 |

4 m gives the same medians as 6.5 m in the crossing, the one-way door and the circle. 3 m is slower in the crossing (1.33 times
the shortest against 1.23). Both ways, the finished share goes from 34 % to 86 % over the 12 runs, and by up to 27
points between seeds of one variant: a jam that breaks or not by chance. 3 m does better there on 2 seeds of 3, too few to tell; to look
at again if the jam itself is worked on. None of the variants was tested against the failed criterion with 5 seeds.

## 2026-12-21 — Step 6c: RVO by sampling

`avoid-rvo` (`src/sim/avoid/rvo.h`), written from the ICRA 2008 paper: each agent tries the wanted velocity, its current
one, zero and 64 random ones, and keeps the smallest penalty (distance to the wanted velocity + weight / time before
the first collision, judged with the reciprocal relative velocity). Same neighbors, walls and acceleration limit as
ORCA. Two choices are ours, not the paper's: what an overlap that already exists costs (nothing if the two bodies part
within 0.25 s), and that walls rule out a candidate before any penalty.

### Checks
Time to collision against stepping the two disks (3,000 random pairs). Two agents face to face pass without touching,
with ORCA and with RVO (20 seeds each, less than 1 mm). Leaving a candidate as soon as it is beaten halves the
cost (crossing: 8,317 → 4,075 ns per agent per tick) and gives the same final fingerprint.

### Weight and number of candidates
Chosen on seeds 101–103, not on the seeds of the results. Medians in the crossing:

| Weight | Candidates | Finished | Travel p50 | Overlaps per agent per tick | Depth p99 |
|---:|---:|---:|---:|---:|---:|
| 0.25 | 64 | 3 % | – | 0.371 | 17 cm |
| 0.5 | 64 | 100 % | 2.35 | 0.159 | 19 cm |
| 1 | 64 | 75 % | 2.95 | 0.088 | 21 cm |
| 2 (kept) | 64 | 100 % | 2.72 | 0.045 | 17 cm |
| 0.5 | 256 | 100 % | 1.87 | 0.049 | 17 cm |
| 1 | 256 | 100 % | 2.32 | 0.043 | 17 cm |

256 candidates cost 2.3 to 2.9 times as much and walk faster, but ORCA stays ahead (1.16 on its own seeds) for less. No
variant gets the depth under 14 cm in any scene, nor more than 13 % of the agents through the door both ways.

### Results (5 seeds, `results/step6/report.md`)
- **RVO fails the three criteria**: overlap depth p99 up to 33 cm on the worst seed, 86.5 % finished in the crossing on
  the worst seed, and the door both ways is shut (1.3 % finished).
- It overlaps less often than ORCA but far deeper: ORCA packs bodies in contact within a centimeter or two (p99), RVO leaves gaps, then
  misses.
- **The guess that RVO is more restless holds**: mean acceleration of 0.43–0.65 m/s² against 0.34–0.44 for ORCA. The
  separation is the most restless of all, 0.7–1.2 m/s².
- **ORCA is the method for the city (step 6d)**, but not before something is done about two crowds meeting in a door.

### Indicative cost (load 27 %, one run at a time in rotation, 4 runs, first 20 s; not results)

| Scene | Separation | ORCA | RVO |
|---|---:|---:|---:|
| Crossing, ns per agent per tick | 343 | 1,568 | 3,780 |
| Circle | 153 | 1,103 | 3,080 |

ORCA costs 5 to 7 times the separation (guess of the plan: 3 to 10), RVO 2.4 to 2.8 times ORCA.

## 2026-12-21 — Step 6: keeping right does not clear the door

Rule tried on the door used both ways: each group keeps to its right (`door-lanes`). It only changes the velocity the agents
want, so every method can use it and it costs next to nothing. Two criteria fixed before: at most half the stuck agents of the
separation without the rule, and 95 % finished in 120 s on the worst seed.

### Variants, ORCA, seeds 101–103

| Variant | Finished, by seed |
|---|---|
| No rule | 30, 27, 100 % |
| Each group aims at its half of the door | 39, 38, 65 % |
| ... and queues on its side of the axis, joined 3 m from the wall (kept) | 77, 74, 79 % |
| ... joined 6 m from the wall | 59, 50, 56 % |
| Kept variant, and those who come out step 2 m aside | 87, 80, 58 % |
| ... 4 m aside | 64, 51, 54 % |

Aiming at half of the door is not enough: the queue spreads along the whole wall and closes the way out of the others.

### Result, seeds 1–5 (`results/step6/report.md`)
**Both criteria fail.** ORCA: 54 % finished against 53 % without the rule (median), 47 % on the worst seed; 84 % stuck at
least once against 92 %. RVO goes from 1 % to 21 %. Separation loses a little (94 % against 96 %).

- **The gain on seeds 101–103 did not carry over.** Six variants compared on three seeds, for a jam that breaks or not
  by chance: the best of them was partly luck. More seeds are needed to choose anything in this scene.
- **The "stuck" criterion could not be met by any rule.** Through the same door one way, with nobody in front, ORCA already
  has 46 % of the agents stuck at least once: they queue. The bar was 19 %. It is reported as failed, and needs to be
  replaced (finished share and flow measure the jam; the stuck share measures the queue).
- Next idea: let the door pass one group at a time.

## 2026-12-22 — Step 6: one group at a time clears the door with ORCA

Second rule for the door used both ways (`door-turns`, `DoorGate` in `src/sim/avoid/scene.h`). The door is open to one group
for 1,200 ticks at most (20 s), less if nobody of that group is left; it closes only if the other group waits, and opens to
it once those in the door are 1 m out. Those who wait stand 5 m away and leave the way out free. Criterion fixed before:
95 % finished in 120 s on the worst seed. No criterion on stuck agents, for the reason given in the previous entry.

### What went wrong on the way (ORCA, seeds 101–110, finished by seed)
- **First version, 14–41 %, worse than no rule.** The door closed at tick 600 and, in the traced runs, never opened again: it
  waited for the ground around it to be empty, and that is where the others were waiting. They also stood 1 m from the wall,
  in the way out.
- **Waiting farther away, only those who come through count: 36–100 %** (600 ticks), 82–100 % (1,200 ticks). Waiting agents
  still slipped into the closed door; one closing lasted 4,500 ticks.
- **A closed door is a wall for those it is closed to**: settings compared below.
- **The test then found both groups in the door for 157 ticks, with RVO only.** The way left open was going back in after
  coming out; making the door a wall behind them too brought it to 0. ORCA's trial results did not change.

| Open, ticks | Way out, half width | Waiting distance | Finished, worst of 10 seeds | Slowest seed that finished everyone |
|---:|---:|---:|---:|---:|
| 600 | 1.5 m | 3 m | 74 % | 115 s |
| 1,200 | 1.5 m | 3 m | 54 % | 93 s |
| 1,200 | 2 m | 3 m | 100 % | 113 s |
| 1,200 | 2 m | 5 m | 100 % | 91 s |
| 1,200 (kept) | 1.5 m | 5 m | 100 % | 88 s |

(1,800 ticks at 3 m also finishes at least 99.5 % everywhere, but one seed needs the whole 120 s.)

### Result, seeds 1–5 (`results/step6/report.md`)
- **ORCA passes: everybody has finished on every seed**, in 81 to 88 s, against 53 % (median) without the rule. Overlap depth
  p99 0.6 cm. Door flow 4.0/s, against 5.4/s one way.
- **RVO fails**: 87 % (median), 69 % on the worst seed, up from 1 %.
- **Separation loses**: 76 % against 96 % without the rule. Its agents squeeze through each other anyway, so taking turns
  only costs them time.
- Tested: the two groups are never in the door together (three methods, 4,800 ticks, one seed).

Limits: one door, 2 m wide, 150 agents on each side, and a gate that knows every agent. In the city it needs a cheap way to
count who waits at each door.

## 2026-12-22 — Step 6d: ORCA in the city jams at the density of the project

`city-flow-orca` (scalar reference) and `city-flow-orca-simd` (same storage and threads as the fast city, ORCA one agent at a
time). Both use the code of the scenes, now in `src/sim/avoid/orca_agent.h`; 18 scene runs give the same results as before the
move. Same bits every tick for 1, 2 and 6 threads (3 crowds, 700 ticks).

### Before coding: where separation gives up (seeds 1–3, 20,000 agents)
About a third of the agents that move less than 1 m in 5 s are within 5 m of a door, half are on open ground. Those have 2
neighbors within 1 m, about as many as anybody, and still move at 0.6 m/s: they are not in a jam.

### Result, seeds 1–5 (`results/step6d/report.md`), medians per agent per minute

| Agents | Per m² | Given up, separation | Given up, ORCA | Arrivals, separation | Arrivals, ORCA |
|---:|---:|---:|---:|---:|---:|
| 20,000 | 0.25 | 0.295 | 0.978 | 0.109 | 0.148 |
| 5,000 | 0.25 | 0.256 | 1.472 | 0.404 | 0.495 |
| 5,000 | 0.1 | 0.225 | 0.084 | 0.257 | 0.459 |
| 5,000 | 0.05 | 0.114 | 0.019 | 0.190 | 0.316 |

- **The criteria fixed before fail**: at most half the routes given up (3.3 times as many instead), and at most half near the
  doors (1.9 times as many). Arrivals are up by a third.
- **ORCA wins in thin crowds**: at 0.05 per m², 6 times fewer routes given up and 66 % more arrivals. At 0.1 it wins on the
  median, but its worst seed gives up more than separation's (0.484 against 0.277).
- **Dense, it jams.** Agents that stand still have 9 neighbors within 1 m after 80 s, half of them are in ten places, and
  their number grows with time (seed 103: 570, 676, 925, 1,624 every 20 s). With separation it stays near 500: agents walk
  through each other, so nothing can block. The counts for ORCA therefore depend on when they are taken (60 to 120 s here).
- **Doors are a quarter of it.** Letting one group through at a time would leave the other three quarters.

### Tried and dropped
Turning the wanted velocity to the right (by 0.2 and 0.5 of its length, 5,000 agents at 0.25, seeds 101 and 103): given up
0.54–0.58 against 0.57–0.59 without. No gain.

### Indicative cost (three runs at once on a busy machine; not a result)
Median tick at 20,000 agents, 5 threads: 13–14 ms with ORCA, 2.3–2.6 ms with separation.

## 2026-12-22 — Idle machine: steps 4, 5b and 6

One batch, commit 751a7f8, CPU load 8.6 % before measuring (limit 10 %). The first tries had to wait: Windows Defender and WMI
kept about two cores busy.

### Step 4, after the fix of the p99 spikes (previous run: 2026-12-21, load 7.1 %)

| Threads | Agents in budget, before | After | p99 at 50,000, before | After | p99 at 400,000, before | After |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 90,002 | 98,684 | 2.11 ms | 2.00 ms | 17.79 ms | 16.74 ms |
| 6 | 333,684 | 383,770 | 1.04 ms | 0.52 ms | 4.72 ms | 4.18 ms |

- Medians did not move (at most 2 %); the p99 did. On 6 threads it is halved at 50,000 agents and 11 % lower at 400,000.
- Not all of it is the fix: 1 thread, which has no barrier, also gains 5–6 % on the same p99. The two runs are an evening
  apart, not interleaved.
- **The 6-thread target is still not met**, by 4 %: 4.18 ms at 400,000 agents. 8 threads and more meet it.

### Step 5b: the fast city, separation, 10 destinations
Flow fields: 42,841 agents on 1 thread, 173,345 on 6. HPA*: 13,914 on 1 thread, more than 40,000 on 6 (3.59 ms at the
largest count measured, so the limit is close above).

### Step 6: cost of the methods (scalar, 1 thread, ns per agent per tick, medians over 5 seeds)

| Scene | Separation | ORCA | RVO |
|---|---:|---:|---:|
| Crossing | 242 | 1,373 | 3,279 |
| Door, one way | 255 | 1,517 | 3,198 |
| Door, both ways | 220 | 1,924 | 3,830 |
| Circle | 108 | 1,068 | 2,449 |

ORCA costs 6 to 10 times the separation (guess of the plan: 3 to 10), and RVO 2.0 to 2.4 times ORCA.

## 2026-12-22 — Step 6d: ORCA with separation in the crowd

`city-flow-mixed` and `city-flow-mixed-simd`: an agent with at least K neighbors within R uses the separation at that tick, ORCA
otherwise (`orca::crowded`). Same criteria as for ORCA. Same bits as the scalar version for 1, 2 and 6 threads. The bench can
now count overlaps in the city (`--overlap-every`), checked against every pair on random positions.

### Choice of K and R (seeds 101–103, medians per agent per minute)

| Rule | Given up, 5,000 agents | Arrivals | Given up, 20,000 agents | Arrivals |
|---|---:|---:|---:|---:|
| Separation | 0.244 | 0.406 | 0.282 | 0.111 |
| ORCA | 0.588 | 0.534 | 0.963 | 0.162 |
| 2 within 0.7 m | 0.271 | 0.543 | 0.288 | 0.166 |
| 3 within 0.7 m | 0.298 | 0.571 | 0.316 | 0.175 |
| 3 within 1 m | 0.291 | 0.506 | – | – |
| 4 within 1 m (kept) | 0.295 | 0.557 | 0.291 | 0.173 |
| 6 within 1 m | 0.341 | 0.581 | – | – |
| 8 within 1 m | 0.382 | 0.594 | – | – |

The rules kept for the second round are close to each other: the choice between them is not a finding.

### Result, seeds 1–5, 20,000 agents at 0.25 per m² (`results/step6d/report.md`)

| Method | Given up | Arrivals | Overlaps per agent | Overlap depth p99 |
|---|---:|---:|---:|---:|
| Separation | 0.295 | 0.109 | 0.071 | 40 cm |
| ORCA | 0.978 | 0.148 | 0.619 | under 1 cm |
| Mixed | 0.322 | 0.157 | 0.200 | 35 cm |

- **The main criterion fails**: as many routes given up as with separation (9 % more), not half.
- **The jams are gone, and arrivals are up by 44 %.** It is the best of the three for arrivals at this density.
- The price: agents walk through each other again in the crowd, and overlap more often than with separation alone.
- In thin crowds (0.05 and 0.1 per m²) plain ORCA stays ahead of the mix on both medians.

### Who still gives up (two seeds, 40 to 80 s)
With the mix they are not stuck in place: they move at 0.8 m/s, three quarters of them in a street, with 1.6 agents walking
against them within 1.5 m (0.4 with separation). A guess, not tested: the flow fields send both directions along the same
line, and no avoidance method can fix that.

The cost of the mix is not measured yet: the machine was busy.

## 2026-12-22 — Step 6d: routes that avoid the crowd

`--crowd-routes`, for every `city-flow*` version: agents are counted per cell and walking direction every 15 ticks
(`sim/nav/crowd_map.h`), and the flow fields are rebuilt in turn, for ever, with an extra cost for crowded cells, higher when the
crowd there walks against the step. Agents follow the old field until the new one is complete. The work is counted in settled cells,
never in time. Same criteria as for ORCA. The idea of one field that holds both the route and the crowd is not new: Treuille,
Cooper, Popović, "Continuum Crowds", ACM Transactions on Graphics 25(3), 2006. Nothing was taken from it but that.

### Before coding: is it the routes? (seeds 101 and 103, 20,000 agents, 40 to 80 s)

| | Separation | Mixed |
|---|---:|---:|
| Agents walking against a moving agent, within 1.5 m | 0.36 / 0.39 | 1.12 / 1.21 |
| Same, around an agent that is not getting anywhere | 0.43 / 0.48 | 1.74 / 1.51 |
| Agents standing in the busiest 10 % of the cells | 42 / 45 % | 59 / 61 % |

Half right. Agents do pile up in a few streets, with others walking against them. But they are not on one line: the six meters
across a street hold 14 to 22 % of the agents each (streets along y only).

### Choice of the weights (cost per agent in the cell : on top if it walks against the step; a straight step costs 10)

Medians per agent per minute, seeds 101–103. Here "mixed" still switches at 4 neighbors, and rebuilding gets 1/5 of the path budget.

| Method and weights | Given up, 5,000 agents | Arrivals | Given up, 20,000 agents | Arrivals |
|---|---:|---:|---:|---:|
| Mixed, shortest routes | 0.295 | 0.557 | 0.291 | 0.173 |
| Mixed, 5 : 0 | 0.151 | 0.664 | – | – |
| Mixed, 0 : 20 | 0.200 | 0.614 | – | – |
| Mixed, 5 : 20 | 0.095 | 0.668 | 0.171 | 0.202 |
| Mixed, 10 : 40 (kept) | 0.074 | 0.629 | 0.146 | 0.186 |
| Mixed, 20 : 80 | 0.085 | 0.570 | 0.140 | 0.160 |
| ORCA, 5 : 20 | 0.044 | 0.734 | 0.317 | 0.203 |
| ORCA, 10 : 40 | – | – | 0.221 | 0.190 |
| ORCA, 20 : 80 | 0.061 | 0.610 | 0.145 | 0.170 |
| Separation, 5 : 20 | 0.211 | 0.399 | – | – |
| Separation, 20 : 80 | 0.246 | 0.343 | – | – |

Both costs help, and more together. Heavier weights trade arrivals for fewer routes given up.

### Two more settings (20,000 agents, mixed, 10 : 40, seeds 101–103)

| Setting | Given up | Arrivals |
|---|---:|---:|
| 4 neighbors, 1/5 of the budget | 0.146 | 0.186 |
| 6 neighbors | 0.141 | 0.201 |
| 8 neighbors | 0.137 | 0.200 |
| 4 neighbors, the whole budget | 0.132 | 0.198 |

Then on seeds 101–105: 6 neighbors with 1/5 of the budget 0.141 and 0.197; **6 neighbors with half of it (kept) 0.120 and
0.204**; separation 0.282 and 0.111. The mix without crowd routes now switches at 6 neighbors too, so its line in the report is
not the one of the section above.

### Result, seeds 1–5, 20,000 agents at 0.25 per m² (`results/step6d/report.md`)

| Method | Given up | near a door | Arrivals | Overlaps per agent | Overlap depth p99 |
|---|---:|---:|---:|---:|---:|
| Separation | 0.295 | 0.125 | 0.109 | 0.071 | 40 cm |
| Separation + crowd routes | 0.265 | 0.121 | 0.107 | 0.037 | 40 cm |
| ORCA | 0.978 | 0.236 | 0.148 | 0.619 | under 1 cm |
| ORCA + crowd routes | 0.145 | 0.037 | 0.203 | 0.093 | 1 cm |
| Mixed | 0.385 | 0.092 | 0.169 | 0.259 | 35 cm |
| Mixed + crowd routes | 0.137 | 0.036 | 0.194 | 0.060 | 33 cm |

- **All three criteria pass, for ORCA and for the mix**: less than half the routes given up with separation, 86 and 78 % more
  arrivals, and less than a third of the routes given up near a door. The doors of the city need no rule of their own.
- **ORCA no longer needs the mix here.** The two are close (0.145 and 0.137, 0.203 and 0.194) and ORCA alone overlaps by 1 cm, not
  33. The mix keeps a better worst seed at 5,000 agents (0.167 against 0.295 given up). The weights were chosen for the mix.
- Separation alone gains little: it needed better avoidance and better routes, not one of the two.
- **The price in thin crowds**: at 0.05 and 0.1 per m², arrivals drop by 4 to 13 % with ORCA and the mix (detours for nothing), while
  fewer routes are given up.

### Why it works, and the oscillation feared in the plan (mixed, seeds 101 and 103, 40 to 80 s)

| | Shortest routes | Crowd routes |
|---|---:|---:|
| Agents standing in the busiest 10 % of the cells | 65 / 69 % | 46 / 51 % |
| Agents walking against a moving agent, within 1.5 m | 1.54 / 1.66 | 1.06 / 1.22 |
| Same, around an agent that is not getting anywhere | 2.61 / 2.50 | 2.22 / 2.27 |
| Agents told to turn back by a rebuilt field, per agent per minute | – | 0.94 / 0.89 |

- The agents spread over more streets. The two directions mix less, but they do not part into clean lanes.
- **The oscillation exists**: all ten fields are rebuilt every 1.3 s, and each time about 2 % of the agents see the direction of
  their cell turn by more than 90 degrees. It does not undo the gain. Not looked into: how many of these last longer than one rebuild.

The cost of the mix and of the crowd routes is not measured yet: the machine was busy.

## 2026-12-22 — Step 6e: the video of the door

`python tools/run_all.py --steps 6e` writes `results/figures/step6_door.mp4`: the four ways through the door, side by side, 120 s
in 30 s, seed 1 (the first seed of the report, not a picked one). The bench writes the positions (`--positions-csv`) and
`tools/door_video.py` draws them: no window, so it does not depend on the viewer being in front, nor on the load of the machine.
Encoded at quality 30: 4.0 MB, against 7.3 MB at quality 24, with only slightly softer edges.

What the video shows that the numbers do not:
- With separation, agents are pushed over the edge of the walls: only their center is stopped, their body is not.
- ORCA jams and clears in bursts: 137 agents arrive in the first 64 s, 9 in the next 48 s, 39 in the last 8 s.
- RVO freezes in the first seconds: 4 agents arrive in 120 s.

## 2026-12-22 — Step 7: levels of detail

`--lod-near`, `--lod-middle`, `--lod-far` for the ORCA city (`sim/city/lod.h`): the farther an agent is from the camera (the middle of
the world), the less often it decides: every tick, every 4 ticks, every 16 ticks, then abstract (every 16 ticks, along its flow field at
0.8 of its speed, without neighbors). Everybody moves at every tick, stopped by the walls. Turns are taken by agent id. Same bits as
the scalar version for 1, 2 and 6 threads; without levels, same bits as before.

### Is a difference real? The noise floor
A crowd is chaotic: change one agent and a minute later everybody is elsewhere. So the full simulation is compared with itself, with
the few agents in the corners (more than 190 m away) deciding every 4 ticks. That alone moves 4.6 % of the agents to another tile
of the density map. First try, dropped: a path budget 2 units larger. It gave the same bits, a field takes as many ticks to build.

### Speed of an abstract agent
Kept at 0.8 of the wanted speed. With everybody abstract (seeds 101 and 102): 5 % more arrivals than the full simulation and a useful
speed 8 % lower. No single speed fits both.

### Settings (seeds 101–103, medians)

| Distances: 1/4, 1/16, abstract | Arrivals | Given up | Misplaced agents | Neighbor tests per agent |
|---|---:|---:|---:|---:|
| full | 0.212 | 0.133 | – | 88.3 |
| 40 m, –, – | 0.205 | 0.175 | 5.0 % | 36.2 |
| 40, 80, – | 0.192 | 0.199 | 6.6 % | 29.2 |
| 40, 80, 120 | 0.184 | 0.247 | 7.4 % | 25.6 |
| 40, –, 80 (added) | 0.195 | 0.116 | 8.9 % | 24.1 |
| –, –, 40 | 0.232 | 0.014 | 10.7 % | 13.0 |

The last one is out: agents come into view on top of each other (overlap depth p99 40.6 cm within 40 m). A ring of 1/4 between the
abstract agents and the camera is enough to pull them apart (under 2 cm).

### Result, seeds 1–5, 20,000 agents (`results/step7/report.md`)

| Setting | Arrivals | Useful speed | Misplaced (noise 4.6 %) | Overlaps near the camera | Neighbor tests | Error criteria |
|---|---:|---:|---:|---:|---:|---|
| 1/4 | −6.8 % | 0.0 % | 5.3 % | 1.18 times | −62 % | PASS |
| 1/4, 1/16 | −14.1 % | −0.7 % | 6.1 % | 1.11 times | −73 % | FAIL (arrivals) |
| 1/4, 1/16, abstract | −14.5 % | −3.8 % | 7.5 % | 0.85 times | −75 % | FAIL (arrivals) |
| 1/4, abstract | −6.7 % | −6.0 % | 8.4 % | 0.79 times | −79 % | PASS |

- **ORCA every 16 ticks is the worst of both**: it still looks at the others, but too late, and agents block each other. Not
  looking at them at all, far away, is both cheaper and closer to the full simulation.
- Not in the criteria, but seen: with 1/4 alone, 31 % more routes are given up than in the full simulation; with 1/4 and abstract, 46 % fewer,
  since abstract agents cannot block each other. The levels keep the flow of the city, not its jams.
- Fewer neighbor tests is not a cost: sorting, moving and rebuilding the fields are still done for everybody. **The agents in the
  budget, and the last criterion (twice as many on 6 threads), are not measured yet**: the machine was busy.
- The camera does not move. A moving one would bring more agents into view per second.

## 2026-12-22 — City costs: a first sweep thrown away

Steps 6d and 7 were timed on a machine that passed the 10 % gate (8.4 % and 8.8 %), and the numbers are not kept. The gate
looks at the load before the runs; bursts came during them. The runs of a point do the same work tick by tick, so they can
be compared: the full simulation with 5,000 agents on 6 threads gave a p99 of 29.8, 2.65 and 2.61 ms. Bursts last tens of
ticks, mostly in one run out of three. Which program caused them is not known.

- With the rule now in `docs/measurement.md` (a run whose p99 is above 1.5 times the median of the runs, by more than
  0.5 ms), 6 points of 36 in step 6d and 16 of 45 in step 7 were disturbed. The rule was written after seeing this sweep and
  before the next one; it applies to every point, and a point is measured again as a whole.
- It changes a verdict: the 1/4 setting came out at 1.14 times the agents of the full simulation, a FAIL, with a p99 at
  20,000 agents of 26.1, 3.56 and 3.55 ms.
- Indications only, from points the rule keeps, 6 threads: full simulation 3.9 ms at 10,000 agents; 1/4 then abstract
  4.1 ms at 40,000.

A second sweep was stopped early because another program had filled the memory. The costs are still to be measured.

## 2026-12-22 — Steps 6d and 7: the costs, on an idle machine

New sweep, load 3.6 % and 8.3 % before the runs. No point out of 81 was disturbed, so nothing was measured again and the new
rule changed no number. The same configuration appears in both steps, with 30 s and 10 s of warm-up: 11,775 and 11,794 agents.

### Agents in the budget (p99 ≤ 4 ms, interpolated)

| City at 0.25 agents per m², flow fields | 1 thread | 6 threads | ns per agent, 10,000 agents, 1 / 6 threads |
|---|---:|---:|---:|
| separation | above 10,000 | above 20,000 | 102 / 21 |
| ORCA | 2,866 | 16,076 | 1,034 / 200 |
| mixed | 2,808 | 15,771 | 1,073 / 210 |
| ORCA + crowd routes | 2,550 | 11,775 | 1,026 / 298 |
| mixed + crowd routes | 2,546 | 11,569 | 1,036 / 302 |

- In the city ORCA costs about 10 times the separation, the top of the guess of the plan (3 to 10).
- The mix is not cheaper than ORCA: it saves nothing on the budget.
- Crowd routes add 1.1 to 1.2 ms per tick to separation on 6 threads, at 5,000, 10,000 and 20,000 agents alike. This fixed cost
  is more than a quarter of the budget: ORCA loses 27 % of its agents on 6 threads. That is the price of a city that does not jam.

### Levels of detail

| Setting | 1 thread | 6 threads | against full, 6 threads (criterion: 2) |
|---|---:|---:|---:|
| full | 2,816 | 11,794 | 1 |
| 1/4 | 5,986 | 28,663 | 2.43, PASS |
| 1/4, 1/16 | 7,009 | 38,643 | 3.28, PASS |
| 1/4, 1/16, abstract | 6,451 | 48,916 | 4.15, PASS |
| 1/4, abstract | 8,649 | 50,654 | 4.29, PASS |

- **1/4 beyond 40 m, then abstract beyond 80 m, passes every criterion and is also the fastest setting on 6 threads.** The two
  settings with 1/16 pass on cost and still fail on arrivals.
- The first sweep had 1/4 at 1.14 (FAIL). It was the bursts.
- **With abstract agents the crowd count sets the p99.** At 40,000 agents the 20 slowest ticks of 300 are exactly the ticks
  0, 15, 30..., when the agents are counted for the crowd routes: 3.4 ms on average against 1.7 to 2.0 ms for the others. One
  tick in 15 is more than 1 % of the ticks, so the p99 is a counting tick. Spreading or splitting this work is the next thing to
  try. At 80,000 another slow tick appears every 30 ticks, not explained.
- The gain depends on the scene: the area around the camera keeps the same number of agents whatever the size of the city, so the
  ratio grows with the agent count.

## 2026-12-22 — The crowd count on every thread

The count of the agents for the crowd routes, every 15 ticks, and the average of the counts, before each rebuild of a field,
ran on one thread. Both are integer sums, so they can be split without changing a bit: relaxed atomic additions for the count,
ranges of cells for the average. Same final fingerprint as before on 1 and 6 threads; tests unchanged.

Old and new program in alternation, 5 runs of 300 ticks each, load 3 to 7 % before (not the official sweep), median / p99 in ms:

| ORCA + crowd routes | Threads | Before | After |
|---|---:|---:|---:|
| full, 10,000 agents | 6 | 2.89 / 3.83 | 2.81 / 3.33 |
| 1/4 then abstract, 40,000 | 6 | 1.96 / 3.64 | 1.94 / 2.51 |
| 1/4 then abstract, 80,000 | 6 | 2.21 / 4.63 | 2.20 / 2.95 |
| 1/4 then abstract, 10,000 | 1 | 3.51 / 4.18 | 3.47 / 4.08 |

The median does not move: this work was in one tick out of 15, and only the p99 sees it. The slow tick every 30 ticks at 80,000
agents shrinks too: most of it was the average of the counts. On one thread nothing changes, as expected.

Not tried: counting a fifteenth of the agents at each tick. It would also help on one thread, but it changes the simulation, so
every count of steps 6d and 7 would have to be redone.

### The official sweep with this version

Load 3.9 % and 5.1 % before the runs, no point disturbed out of 86. The counts of both steps are the same as before, to the last
digit. Agents in the budget (p99 ≤ 4 ms, interpolated):

| Setting | 1 thread | 6 threads, before | 6 threads, now | against full (criterion: 2) |
|---|---:|---:|---:|---:|
| full | 2,846 | 11,794 | 12,337 | 1 |
| 1/4 | 5,885 | 28,663 | 39,552 | 3.21 |
| 1/4, 1/16 | 6,806 | 38,643 | 84,616 | 6.86 |
| 1/4, 1/16, abstract | 6,812 | 48,916 | 115,497 | 9.36 |
| 1/4, abstract | 8,743 | 50,654 | **128,926** | 10.45 |

In step 6d, ORCA with crowd routes goes from 11,775 to 11,967 agents on 6 threads. ORCA alone, which this change does not touch,
went from 16,076 to 15,794: differences of 2 % between two sweeps mean nothing.

- 128,926 lies between two distant points: 80,000 agents (p99 3.01 ms) and 160,000 (4.55 ms).
- The report of step 7 says "dirty": the results of step 6d, measured just before, were not committed yet. The commit that followed
  holds results and text only, no code.
- Checked at 80,000 and 160,000 agents: nobody waits for a route, and the cost is the same after 10, 30 or 60 s of warm-up.
- **What the number does not say.** The errors were measured with 20,000 agents. The path budget is fixed, so in a larger city a
  field takes longer to rebuild: ten fields take about 1.3 s with 20,000 agents and 5 s with 80,000. Routes react to the crowd
  later, and what this does to arrivals is not measured.

## 2026-12-22 — Step 8: the video and the one-page README

- `--frames-bin` writes the map and the position of every agent (2 x 16 bits, 160 MB for 17 s); `tools/city_video.py` draws them.
  No window is opened, so the video can be made on a busy machine: `python tools/run_all.py --steps 8v`.
- The city part shows 80,000 agents because this count was measured under the budget, unlike the interpolated 128,926. The tick time
  on screen is read from `results/step7/cost.csv`; it was measured apart, since recording empties the caches between ticks.
- Seen from far away, agents are drawn larger than they are. At their true size, 0.3 pixel, they could not be seen.

## 2026-12-22 — The city in a web page

- `src/web`: the city with ORCA, crowd routes and the levels of detail, 2,000 to 40,000 agents, on one thread. Threads in a page
  need two HTTP headers (COOP and COEP) that GitHub Pages does not let one set. The page and its program weigh 400 KB.
- **The state is the same bit for bit as in the native program**, on ten cases from the naive version to the levels of detail
  (`tools/web_check.py`): another compiler, 128-bit vectors in place of 256, same final fingerprint. The rules of determinism were
  written for threads; they also carry to another machine.
- Two instructions had no equivalent (`popcnt`, `tzcnt`) and are replaced for this target only.
- Seen, not measured (busy machine, headless Chrome): 20,000 agents with levels of detail take about 6 ms per tick.

## 2026-12-22 — Track B1a: a village with smart objects

The question of track B1: can 10,000 inhabitants decide their whole day within the 4 ms, moves included, and which architecture
(state machine, behavior tree, utility) costs the least and is the easiest to change? The criteria are fixed before the code.

- The city of step 5 gets a use for every building: homes and workshops in turn, one tavern for ten buildings, benches on the
  squares. 200 m for 10,000 people make 18 to 20 homes and workshops and about 10,000 objects.
- **Room is tight.** 20,000 beds and workplaces do not fit in 15,000 indoor cells at one place each: an object serves 2 or 3 people.
- **One tavern cannot feed everyone.** Two meals a day are 40,000 passages through its few doors in a day of 48 minutes, more than
  the 1 to 2 people per second and meter that a door lets through. One object in eight of homes and workshops is thus a counter.
- Homes and workplaces at most 100 m apart: matched in the order of the buildings, then mixed by random swaps. The first version
  left 11 to 45 people too far away on 4 seeds of 10, found by the test; it now goes on swapping until nobody is.
- Places are asked for in parallel and given on one thread in ascending id. Test: 3,000 people ask 29,536 times for 400 objects
  chosen at random, 2,530 refusals, 0 conflict in 1,200 ticks, same state on 1, 2 and 6 threads, and as a plain model on sets.

## 2026-12-22 — Track B1b: walking to one of 10,000 objects

A flow field for each object does not fit, so a trip follows a shared field to the place, then a path of its own inside (A* on 30 x
30 cells at most). Tuned on seeds 101 and 102, everyone leaving within 2 hours of the village (4 minutes).

- **One field per building jams for ever.** Everyone enters by the nearest door, which may open on the wrong room; two groups then
  meet at the inner door, and ORCA never clears a door used both ways (step 6). 56 and 72 people of 10,000 never arrived, all of them
  at one inner door per seed. **One field per room** (46 instead of 25) sends people to the right door: everyone arrives, 0.4 to
  0.8 % of the walking time blocked instead of 4.8 to 6.0 %.
- **Doors used both ways** still jam when half the village goes to work while the other half comes home: 7,984 arrivals of 10,000,
  13.5 % of the time blocked. Letting one group through at a time (step 6) works, but holds people for 20 s, 10 minutes of the
  village, and needs a count of who waits at 60 doors. Instead, **a walker who has not moved 1 m in 5 s squeezes through**: for some
  time it does not look at the others, who still avoid it.

| Squeezes for | Seed 101: arrived | Blocked | Time spent squeezing |
|---:|---:|---:|---:|
| never | 7,984 | 13.5 % | 0 |
| 60, 120 ticks | not finished in the time given | | |
| 240 ticks (kept) | 9,992, the last ones on their way | 2.1 % | 1.7 % |
| 480 ticks | 10,000 | 2.0 % | 3.2 % |
| 900 ticks | 9,999, the last one on its way | 2.0 % | 5.6 % |

- Squeezing hides a weakness of ORCA, it does not repair it: people overlap for those seconds. The share of time is reported.
- Rebuilding the fields one after the other took 1.3 ms of every tick, even with everyone asleep. They are now built eight at a
  time, by eight tasks whatever the number of threads, so the result does not depend on it: a sleeping village went from 1.56 to
  0.53 ms per tick on 6 threads (busy machine, indicative).

## 2026-12-22 — Track B1c and B1d: a day in the life, three ways to decide

Hunger, sleep, company and working hours; a decision every 30 ticks, among 16 places with room at most. A state machine, a behavior
tree and a utility AI get the same situation and only differ in how they choose. Tuned on seeds 101 and 102, reported on seeds 1
to 5 (`results/b1d/report.md`): 10,000 people, from 6:00 to 6:00 the next day.

- **The three architectures pass the seven criteria on every seed**, and the random control fails where it must: 0.2 % of its
  people are at work for 80 % of their hours, up to 817 stay more than 3 h with a hunger of zero. It passes the four
  others (conflicts, blocked on the way, nothing to do, actions given up): those judge the trips and the reservations, not the mind.
- The utility AI is a little better at work (98.5 % of people for 80 % of their hours on the worst seed, against 96.0 %), and drops a
  few more actions (0.74 per person against 0.54). Not a verdict on the architectures: each has its own tuning.
- **What was hard is not to choose but to stick to the choice.** With the first rules everyone did live a decent day, while
  changing their mind all the time. Seed 101, actions given up without cause per person:

| | State machine | Behavior tree | Utility |
|---|---:|---:|---:|
| first version | 2.81 | 5.59 | 2.17 |
| no turning back on the way to work | 0.53 | 2.76 | 1.63 |
| tree: a meal under way comes before work; utility: new weights | 0.53 | 0.53 | 0.69 |

  - "Time to leave" depended on the length of the trip, which gets shorter as one walks: people left, were early, and turned back.
  - A tree has no memory. Someone starving left work, ate until merely hungry, went back to work, and so on. The machine did not have
    this problem, since "eating" is a state with its own end.
- **The behavior tree and the state machine now live almost the same day**, bit for bit the same on seeds 1 and 2. This is not a
  mistake in the wiring: on random situations they never differ as long as hunger is at least 0.1, and below that only for people
  who are not at work or eating, whom the tree always sends to eat (`village day: the tree and the state machine only differ for the
  starving`). On seeds 3 to 5 some people get there and the final states differ, the criteria by 0.4 point at most. The two can thus
  only be told apart by their cost and by the work of changing them, measured in B1e.
- The rush hour was run again with the tables and benches added since: everyone arrives on the five seeds, 3.1 % of the walking time
  blocked at worst (`results/b1b/report.md`).
- Not judged yet: the cost (criterion 6), which needs an idle machine, and the same bits on 1 and 6 threads for a whole day (seen
  on 2 and 4; the tests check 1, 2 and 6 on a village of 900 people).

## 2026-12-22 — Track B1e: timing the decisions, and what it showed at once

`--village-cost` times every tick of a day and the share of the decisions in it; `--mind-bench` gives the same 10,000 situations, met
at 8 hours of the day, to every architecture. `python tools/run_all.py --steps b1e` needs an idle machine and has not been run on
one yet: the times below come from a busy machine and only show orders of magnitude.

- **In the evening, looking for a seat cost 7,200 ns per person, against 160 to 370 at the other hours.** All the seats were taken, and
  everyone went through every object of every full room to find out. Each room now counts its objects with room, by need, and a full
  one is skipped: 210 ns at the same hour. An average over the day would have hidden it.
- **The decisions ran on one thread whatever the number of threads**: they were handed out by tasks of 512, and there are 333 per
  tick. Tasks of 32 now.
- Neither changes a choice: a whole day ends in the published state (seed 1, state machine and utility AI), and the four ways to
  choose pick the same places at the 8 hours.

## 2026-12-22 — Track B1e: the cost of a day, on an idle machine

`results/b1e/report.md`: 10,000 people, seed 1, levels of detail of step 7, every tick of 24 h, three runs, load of 8 % before.

- **The village fits the budget with room to spare**: p99 of the tick from 0.72 to 0.79 ms on 6 threads for the three architectures,
  for 4 ms allowed, and 3.00 ms on one thread (state machine). This is far below the city of step 7 because most people are busy
  with an object, where they cost nothing: only those who walk avoid each other.
- **Deciding is cheap**: 0.013 to 0.016 ms per tick at the median, 0.072 ms at worst at p99 (utility AI), for 0.4 ms allowed. On one
  thread the state machine spends 5 % of the tick on it.
- On the same situations a state machine takes 13 ns per decision, the behavior tree 34 and the utility AI 34. **The guess was wrong**: the
  utility AI was expected to cost 5 to 20 times the state machine, it costs 2.7 times. And finding the candidates, the same for
  all, takes 125 ns: four times the most expensive choice. The architecture is not where the time goes, so it can be
  chosen for how easy it is to change.
- The tick times do not rank the architectures: two runs of the same one differ by up to 20 %, more than the gap between them.
- Rush hours show: 0.83 ms of p99 from 12:00, when everyone goes to eat, 0.36 ms in the middle of the night.
- Limits: one seed; and the criteria on the quality of the day were judged in full simulation, this cost with levels of detail. What
  the levels of detail change to a whole day has not been measured.

## 2026-12-22 — Track B1f: a need added to the three architectures

The need to wash was added to a village that worked, to see what it takes in each architecture. Shared by all: the need, washstands in the
homes, and an eighth criterion fixed before the first run: at least 95 % of people wash in the day. `results/b1d` and `results/b1b` are now
those of the village with washing.

| `mind.cpp`, comments left out | State machine | Behavior tree | Utility |
|---|---:|---:|---:|
| lines added or changed, first version | 5 | 5, and a threshold shared with the machine | 3 |
| criteria failed by the first version on the tuning seeds | 1 (work) | not run | 0 |
| corrections needed afterwards | 2 | the same 2 | 0 |
| lines added or changed in the end | 11, in 4 places | 11, in 5 places | 3, in 3 places |

The machine and the tree share 7 of their 11 lines: two thresholds and the rule "time to wash".

- **The utility AI took the new need without a correction.** Its score already weighs the distance and what else is urgent. In the two
  others every "not now" and "not there" had to be found by watching people fail, then written.
- **First correction, the break.** People went home to wash at noon and came back late. People at work for 80 % of their hours, state
  machine, seeds 101 / 102, for 90 % required:

| | Seed 101 | Seed 102 |
|---|---:|---:|
| 3 places per washstand, no correction | 86.8 % | 85.7 % |
| 3 places, no washing in the break (only 85.1 / 84.5 % wash) | 97.8 % | 97.8 % |
| 6 places, no correction | 92.0 % | 88.3 % |
| 6 places, no washing in the break | 98.0 % | 97.6 % |

  A washstand stays reserved during the walk, so 3 places were too few. Both changes were needed. The places changed for everyone; the
  utility AI passed with 3 as with 6.
- **The first official run failed** (commit d00bcd2, results in 89170de): on seed 5 only 88.7 % (state machine) and 88.5 % (tree) slept 6 h,
  for 95 % required. The two tuning seeds had not shown it.
- **Second correction, the distance.** They took the nearest free washstand, even across the village. Now 30 minutes of walk at most.
  Checked on seeds 103 to 105, not on seed 5; state machine, without and with the limit:

| | Seed 103 | Seed 104 | Seed 105 |
|---|---:|---:|---:|
| sleep 6 h or more | 97.9 → 98.9 % | 98.4 → 98.6 % | 96.3 → 99.1 % |
| requests refused, per person | 10.2 → 1.9 | 8.1 → 1.8 | 14.9 → 4.0 |
| actions given up, per person | 0.87 → 0.91 | 0.83 → 0.85 | 0.83 → 0.95 |

- **The second official run passes the eight criteria for the three architectures on the five seeds** (commit 60eb1da); seed 5 is at 97.9 %
  and 97.5 %. It is no longer a seed never seen: nothing was tuned on it, but it is the one that showed the defect.
- The margin is thin on actions given up: 0.93 per person on the worst seed for the machine and the tree, for 1 allowed (utility 0.74).
- Limits: one need, one author, who wrote the three and knew them. The utility AI also had its weights tuned before (B1d), which this
  count leaves out.

### Everyone at work at 8:00

`results/b1f/report.md`, state machine, five seeds. Working hours start between 7:00 and 9:00; what if everyone started at 8:00?

- **It fails**: on the worst seed 62.8 % of people are at work for 80 % of their hours instead of 96.8 %, and 1.40 actions are given up
  per person instead of 0.93. At the peak 9,885 of the 10,000 people walk at once, against 6,016 (median seed).
- The time blocked stays low (1.9 % of the waking time at worst): people are slowed by the crowd more than stopped by it.

### The video

`python tools/run_all.py --steps b1v` draws `results/figures/village_day.mp4`: 24 hours in 40 seconds, seed 1, utility AI, full simulation.

## 2026-12-22 — Track B1g: is the day still a good one with levels of detail?

The cost of a day was measured with levels of detail and its quality without: nothing said that the village that fits the budget is also
the one where people live well. `results/b1g/report.md`: same five seeds, same eight criteria, levels of detail of B1e. Nothing was tuned.

- **The three architectures pass the eight criteria.** Worst seed, full simulation then levels: sleep 97.9 → 97.3 % (state machine) and
  98.8 → 99.0 % (utility AI), work 96.8 → 97.3 % and 96.9 → 97.4 %.
- The day hardly changes: at most 0.04 h between the medians of the time asleep, at work, with others or walking.
- People are blocked about half as long (0.36 % of the waking time instead of 0.65 %, state machine). Expected, and not a gain: beyond 80 m
  from the middle they walk without looking at the others, so they cannot be stopped by them.
- The camera is in the middle of the village and does not move. A camera in a corner would leave more people far away.

## 2026-12-22 — Track B3a: which line to say (built; not measured on an idle machine)

Track B3: can the 10,000 people of the village tell each other what they saw or heard, within the same 4 ms, without ever saying what they
could not know? First part: choosing a line. What is true is a list of 31 small integers; a rule is a list of criteria on them; the rule with
the most criteria met wins, ties are drawn. The idea is from Elan Ruskin's talk (GDC 2012), read about, not copied.

- Three ways: try every rule; one list per topic sorted by number of criteria, stopped early; one bit per rule for every value of every
  fact, combined 256 rules at a time. **They give the same rule on 48,000 contexts**, for 12 sizes of book from 1 to 10,000 rules.
- A tie goes to the highest hash of (draw, rule number), not to "the n-th found": the order in which rules are found then does not matter,
  and no list of ties has to be kept.
- Books of these sizes are made up, and so are the contexts: half fit a rule drawn at random, since precise rules hardly ever match a
  random context.
- Orders of magnitude, one run on a machine whose load was not checked, one thread, warm caches, **not a result**:

| Rules | Every rule | Sorted lists | Bits |
|---:|---:|---:|---:|
| 200 | 1.4 µs | 0.4 µs | 0.05 µs |
| 1,000 | 8.4 µs | 1.5 µs | 0.09 µs |
| 10,000 | 83 µs | 6.1 µs | 0.23 µs |

- **The guess was too low**: 30 µs were expected to try 10,000 rules, it takes nearly three times that. For the 31 lines per tick of the evening
  that is 2.6 ms on one thread, out of 4.
- **But with 200 rules, about what will be written by hand, trying them all takes 0.05 ms per tick.** The simple version is enough
  there; the bits only matter for a much larger book. They stay because the question was the cost up to 10,000.
- `python tools/run_all.py --steps b3a` measures it on an idle machine, with cold caches too, in about a minute. To be run.

## 2026-12-22 — Track B3b: they talk, and never say what they cannot know (built; cost not measured)

People who sit at the same table or bench talk two by two, 4 to 8 lines, one per minute of the village. Events drawn from the seed (fights,
thefts, quarrels, lost rings, births) are seen by those awake within 10 m with no wall in between. Everyone remembers 16 of them at most, with
who told them. The layer reads the village and never changes it.

- **The proof is a checker that never reads the memories.** From the positions, the events and who said what to whom, it works out who may
  know what and since when, then compares every line: does the speaker know it, from that person, and did they know it before being told?
- **0 false line out of 44,495 about an event**, 1.3 million lines in all, 10,000 people, five seeds (`results/b3b`).
- Two controls, so that the zero means something. When everyone knows everything, it finds 38,731 false lines. When one person gets one false
  memory at 18:00, it finds the two lines where they tell it, and blames none of those who repeat it: they did hear it.
- Same day, bit for bit, with the three ways to find a line and on 2, 4 and 6 threads. Everyone ends the day in the same state as in
  `results/b1g`, where nobody talks: the eight criteria of B1 still hold, without running them again.
- A rule whose text could be wrong is refused when the file is read: "{who} lost a ring" said by the one who lost it, or "{source} told me"
  said by a witness. The checker does not read the words, only what the line claims, so the words have to be tied to the facts.
- **Found while testing: people have almost nothing to tell.** Twenty events a day among 10,000 people, seen by a few dozen each: 2 to 5 % of
  the lines are about one. The criterion of the next part asks for 30 %. More events, on one tuning seed (101):

| Events planned per day | Lines about an event | Memories per person | Forgotten to make room |
|---:|---:|---:|---:|
| 20 | 2.4 % | 0.3 | 0 |
| 100 | 13.8 % | 2.0 | 0 |
| 300 | 27.0 % | 5.0 | 90 |
| 1,000 | 36.0 % | 11.2 | 6,741 |

- 36 % is about the most that these conversations can hold: people who know everything do not go higher (36.2 %), because of the
  greetings, the goodbyes and the small talk. No false line with any of these numbers.
- About one event in twenty never happens: nobody fits (a theft drawn after working hours).
- At most 22 lines to choose in a tick, against about 30 expected.
- The lines are provisional, and it shows: "I can hardly keep my eyes open" comes back several times in one conversation.
- The time all this takes has not been measured: the machine was busy.

## 2026-12-22 — Track B3c: relations, and lines written by hand (built; the official run waits for a human to read the lines)

One event a day for 20 people (500 for the village, 20 before), two more kinds (accidents at work, songs), and most of them small: 2 births and
6 fights out of 100. Everyone knows up to 16 people, starting with a few from their house and their workshop. What one thinks of the
other goes from -100 to 100, one way. It changes with the tone of each line, at the end of a conversation, and after a quarrel or a fight;
below -50 they no longer speak. It decides whom to talk to, the tone, and whether one tells one's own troubles. Moods last from 30 minutes to
3 hours. A trade per workshop, a temper per person. 549 texts in 153 rules, in `data/talk_rules.txt`.

Tuning seeds only, 10,000 people, from 4:00 to 6:00 of the next day:

| | Asked | Seed 101 | Seed 103 |
|---|---:|---:|---:|
| Lines about something the speaker cannot know | 0 | 0 | 0 |
| People who had a conversation | 90 % | 100 % | 100 % |
| Lines about a precise fact | 30 % | 34.5 % | 33.7 % |
| Lines the listener heard in the hour before | at most 10 % | 0.4 % | 0.4 % |

- **What avoids repetition is not the number of rules but the memory of the texts.** A rule has several texts, and those that one of the two
  said or heard among their last 24 are left aside.
- The most precise rule always wins, so a rule that is precise and often true takes over: "You again!" for everyone met the same day,
  yawning for everyone tired in the evening. More texts for these few rules took the repetitions from 1.2 % to 0.4 % (seed 101).
- With one trade drawn for each workshop, 30 of the 60 people in the conversations read were masons. Trades are now given in turn.
- Reading found what no count shows: "I hear your steps at night" said to a stranger, "I saw it" about a song, "thank you for telling me" said by
  someone who was there. Each became one more fact in the rule.
- About 1,100 memories are lost per day to make room, nearly all before being told: 16 is a little short for those who see the most.
- Quarrels and accidents fill the conversations read, although 45 % of the events drawn are songs and lost things: people tell the most important
  first. Not counted.
- The step `b3b` is replaced by `b3c`, which checks the same things and more; the results of B3b are those of their commit.

## 2026-12-23 — Track B3a: the cost of finding a line, on an idle machine

`results/b3a/report.md`, commit 6c4a4ac, load of 3.2 % before, one thread, median of three runs.

- Among 10,000 rules: 68 µs trying them all, 4.7 µs with sorted lists, 0.52 µs with bits, cold caches. The criterion was 1 µs: met by the bits only.
- Among 200 rules: 1.25, 0.34 and 0.10 µs. For 31 lines in a tick, trying every rule costs 0.039 ms on one thread, 1 % of the budget.
- The orders of magnitude noted on 22/12 were 13 to 53 % too high (warm caches both times); the conclusions do not change.

## 2026-12-23 — Track B1e again: the cost of a day with washing, on an idle machine

`results/b1e/report.md`, commit 3bb1c6b, same protocol as on 22/12, load of 9.3 % before. The village now has the need to wash.

| Whole day | Tick, p99, before washing | Now | Decisions, p99, before | Now |
|---|---:|---:|---:|---:|
| State machine, 6 threads | 0.72 ms | 0.81 ms | 0.028 ms | 0.050 ms |
| Behavior tree, 6 threads | 0.79 ms | 0.84 ms | 0.032 ms | 0.054 ms |
| Utility, 6 threads | 0.77 ms | 0.89 ms | 0.072 ms | 0.056 ms |
| State machine, 1 thread | 3.00 ms | 3.17 ms | 0.116 ms | 0.210 ms |

- All the criteria pass, with the same margin: 4 ms allowed for the tick, 0.4 ms for the decisions.
- The tick is 6 to 15 % slower at p99. **Washing is not proven to be the cause**: two runs of the same architecture differ by up to 20 %, and
  the random control, whose choice did not change, is 4 % slower too.
- 14 ns per decision for the state machine, 37 for the tree, 35 for the utility AI, 140 ns to find the candidates: the conclusions of the first
  measurement stand.

## 2026-12-23 — Track B3d: what it costs that 10,000 people talk, on an idle machine

`results/b3d/report.md`, commit 501bb1b, load of 6.3 % before, the day of B1e for the utility AI with the conversations in the tick, three runs.

- **p99 of 0.016 ms on 6 threads, 0.022 ms in the worst hour, for 0.4 ms allowed**; the longest tick of the day spends 0.32 ms on it. The whole
  tick has a p99 of 0.79 to 0.89 ms; without the talk it was 0.89 ms (`results/b1e`), so the talk is lost in the noise of the measurement.
- **Trying every rule is enough**: with 158 rules and at most 20 lines per tick, the bits of B3a change nothing one can see (0.016 against 0.014 ms).
  They would matter for thousands of rules only.
- On one thread: 0.020 ms at p99, out of 3.32 ms for the tick.
- The window can now ask someone what they know (`--talk`): the panel shows their news, and the chain of those who told it, back to the one who
  saw it. It is read from the memories of the people alone; when one of them has forgotten, the chain stops there and says so.
- Conversations are no longer cut: a goodbye never follows a question or a piece of news. They have 5 to 8 lines, and end with a complete exchange.
- Dropped: drawing the news to tell among 300 minutes of importance instead of 60, to hear less about accidents. 41 % of the tellings before and after,
  on the seeds 101 and 103: people know few things at a time, and an accident in a workshop has many witnesses.

## 2026-12-23 — Track B3c: the official run

`results/b3c/report.md`, commit 501bb1b, 10,000 people, seeds 1 to 5, one day each. All the checks pass.

- **0 false line out of 528,917 about an event**, 1,357,438 lines in all. The checker finds 58,759 false lines when people know everything, and the
  2 lines due to one false memory, blaming nobody else.
- 38 to 41 % of the lines are about a precise fact (30 % asked), 0.2 to 0.3 % were heard in the hour before (10 % allowed), and the line most said
  makes 1.3 % of them at most. Everyone ends the day in the same state as without the talk.
- An event is known by 0.7 to 0.8 % of the village at the end of the day, at the median: about 75 people, 50 of whom saw it. The best known one
  reaches 10 to 12 %. How far news goes is the question of track B4.
- The video (`results/figures/news.mp4`) follows the best known event of seed 1: 432 people saw it, 998 know in the end. It is not a typical one.

## 2026-12-23 — Track B4: how far news goes

`results/b4/report.md`, commit 54ad3aa, three days per run, five seeds, villages of 1,500, 4,000 and 10,000 people. All the checks pass: 0 false
line out of 3,617,058.

- **The size of the village changes nothing**: 79, 80 and 87 people know an event after 48 hours, at the median. Half of those people were
  there when it happened.
- **News competes with other news.** With 100 events a day instead of 500 in the village of 10,000, 262 people; with 20, 778. Heads have room
  for 16 events, and people tell the most important first.
- The mean says something else than the median: one event in ten reaches 597 people or more, and the best known one 1,432.
- **An epidemic model where everyone meets everyone is enough**: two numbers per kind of event (how often people tell, how fast they tire),
  tuned on the seeds 101 and 102, are at most 16 % off on the seeds 1 to 5, for 20 % allowed. Tuned on seed 101 only, it was beyond 20 % on seed
  102 for most kinds: the births or the thefts of one day are too few to give the numbers.
- With one telling in 20 wrong, the right version is left in 79 % of the heads after five mouths, close to 0.95^5 (77 %). Mistakes are never put
  right, because nobody compares two versions.
- The village of 10,000 with 20 events a day has not finished talking after 48 hours: 778 is not a ceiling.

## 2026-12-23 — Track C1: villages without bodies (tuned on seeds 101 and 102)

Far from the player a village keeps its decisions, its needs and its reservations, but nobody has a body: a trip is an hour of arrival.

- **How often to decide.** Every 120 ticks changes nothing that matters; every 480 ticks, washing takes 15 to 18 % more time. Kept: 120.
- **How fast to walk.** People do not walk at their top speed, because they turn and avoid each other. At 0.80 of it, the median person walks 10 to 14 % less than in
  the full village; kept: 0.70.
- **Paths when the bodies come back.** Everybody on the way asks for a path in the same tick: with the budget of the single village (20,000 cells
  per tick) that tick took 8 ms. Kept for a world: 3,000 cells per tick.
- **A bug found by track C2.** Without a body, one crosses the square in a straight line, so also the well. Someone who was in it when the player
  arrived stayed in the wall, and the simulation froze if they then changed their mind. They are now put on the nearest free cell; a test does it.
- A lesson about tools: a build tree under `%TEMP%` linked old object files after a switch of branch, and gave results of the old code.
  Build trees now stay in the repository, under `build/`.

## 2026-12-23 — Track B5: seven rules before one that holds (tuned on seeds 101 to 104)

People produce, buy three meals a day and change trade when another one pays better; merchants set prices from their stock; caravans carry goods
where they sell for more. Share of the meals missed on days 91 to 100, ten villages of 10,000 people, seed 101:

| Rule | Meals missed |
|---|---:|
| The price moves with the stock, for ever | 76 % (day 100), prices explode |
| The price turns around a usual price that follows slowly | 54 % |
| The same, and the poor look for another trade every day | 53 to 87 % |
| People compare average wages | 40 to 80 % |
| People imitate someone richer | 32 to 72 % |
| Merchants keep money to buy again | 31 to 65 % |
| First trades taken from a computed balance | 72 to 85 % |
| **Merchants short of money pay less** | 0 to 3 % |

- All of the first ones share one fault: three delays in a chain (the stock, the usual price, the number of workers), so every correction arrives
  too late and too strong. The merchant's empty purse is the first signal that does not wait.
- Slow waves were left (0 to 12 % of the meals missed on seeds 101 to 103). Two changes removed them: the price also looks at how the stock
  moved in 24 hours, and people change trade in proportion to what they would gain. By the weight given to the movement of the stock, 0, 50, 100
  and 200: 90 to 96 %, 98.4 to 99.6 %, 99.6 to 100 % and 99.94 to 100 % of the meals eaten. Kept: 200.
- **The hypothesis was half wrong.** People who change trade were expected to do the work; how the price is set counts at least as much.
- Caravans per village: with 20, the price gap between villages is 44 % against 80 % without any; 60, 32 %; 150, 25 %. Kept: 60.
- Known before the official run: 6 to 13 prices out of 60 move by more than 25 % in the long run, so criterion 2b will fail. It was not relaxed.

## 2026-12-23 — Tracks C1, C2 and B5: the official runs

All at commit f0b39a6; times on an idle machine.

- **C1, 100,000 people** (`results/c1c`): ten villages, one with bodies: p99 of 0.54 ms on 6 threads and 1.98 ms on one. The longest tick when a village
  gets or loses its bodies is 1.77 ms on 6 threads (4.03 ms on one). With bodies everywhere, 2.43 ms at p99, but 4.65 ms at worst. 138 MB.
- **C1, is it the same day** (`results/c1`): yes. A village that nobody watches passes the eight criteria of B1 on five seeds, and the hours of the median
  person are at most 2.6 % away from the full village (10 % allowed).
- **C2** (`results/c2`): six saves of the world of 100,000 people, 14 to 17 MB, 47 to 50 bytes per person without the maps, 25 to 40 ms to make. The worlds
  loaded from them go on with the same bits to the end of the day.
- **B5** (`results/b5`, `results/b5c`): nothing is created or lost in 53,516 checks, 99.975 % of the meals are eaten on the worst seed, a bad harvest is
  forgotten 20 days later, and all of it costs 0.022 ms at p99 on 6 threads. **Two criteria fail and stay as they were written:**
  - 67 prices out of 300 move by more than 25 % between days 11 to 30 and the last 20. They stay between 0.44 and 2.51 times their median, but they do not
    settle: grain and bread go down slowly over the 100 days.
  - Someone missed 7 meals in a row, for 6 allowed. On the four tuning seeds the longest was 3: four seeds were not enough to see it.

## 2026-12-23 — Track B2: who sees and hears what (tuned on seeds 101 to 103)

10,000 people of the village try to notice thieves: a cone of view, a ray against the walls, shouts through the streets. The number of rays per tick
is capped; the question is which pairs get one.

- **The first idea starves everybody.** Rays for the pairs nearest to the player first: those who stand near the player but behind a wall ask again at every
  tick and take all of them. Elsewhere 99.5 % of the thieves in plain sight are never noticed. Serving people by number leaves 75 % of them out.
- **What holds: a deadline for each pair**, 10 ticks near the player and 30 elsewhere, the closest deadline first.
- **A wall stays where it is.** A pair behind a wall gets no new ray until one of the two has moved. A test compares with a ray for every pair at every
  tick: the same notices.
- **"A few hundred rays are enough" was wrong.** Thieves never noticed far from the player, among those in plain sight long enough, with 100 thieves:

  | Rays per tick | Far from the player | Near the player |
  |---:|---:|---:|
  | 100 | 17 to 21 % | |
  | 500 | 0.37 to 0.64 % | one case on seed 101 |
  | **1,000** | 0.08 to 0.16 % | none |

- **The rays are not the expensive part.** One ray costs about 60 ns; on 6 threads, casting all of them costs as much as choosing 1,000. The time goes in
  finding who could see whom. On one thread, tick of 3.0 ms at first; then people stored in the order of the grid, one table of known pairs per
  worker instead of a sort (1,121 to 610 µs for that part), and a search without branches: 0.63 ms at the median.

The official runs (`results/b2`, `results/b2c`, commit 43a3b83, seeds 1 to 5), all the checks pass:

- With 1,000 rays and 100 thieves: 0.05 s to notice near the player and 0.40 s elsewhere at p95; never noticed, none near and 0.02 % elsewhere. 0 false
  notice of 59,391,541. p99 of 0.359 ms on 6 threads, for 0.4 allowed, and 0.756 ms on one.
- Waiting for somebody to move saves 15 % of the rays when all are cast (9,332 to 7,892 per tick). It counts when rays are short: with 200 of them,
  0.7 % never noticed near the player instead of 4.4 %.
- The cap does not pay on 6 threads: every ray cast, 0.372 ms at p99, the same. On one thread, 1.113 ms against 0.756.
- 500 thieves would need more: with 1,000 rays 9.6 % are never noticed far from the player, with 2,000, 0.4 %.

## 2026-12-23 — Track C5: passers-by who do not all search (tuned on seed 101)

10,000 people in the streets of the city go from place to place. With a search for each trip: 0.279 searches per person per minute. Eight other ways to
know where to go, compared on the number of searches, the places where people are, the length of the trips and the trips given up.

| Way | Searches per person per minute | Walked / straight line | People elsewhere than with searches |
|---|---:|---:|---:|
| a search for each trip | 0.279 | 1.14 | |
| groups | 0.171 (÷1.63) | 1.14 | 8.7 % |
| behind a stranger | 0.261 (÷1.07) | 1.14 | 3.7 % |
| stored paths | 0.030 (÷9.3) | 1.14 | 2.9 % |
| a field per place | 0 | | 8.9 % |
| tables of crossroads | 0 | 1.23 | 26.6 % |
| streets at random, by weight | 0 | | 42.8 % |

- **Two criteria were out of reach from the start**, and stay as they were written. Groups: with a half of the people alone or leading, dividing the
  searches by 2 was the best case, not the usual one. Strangers: only 8 % of the people walk behind somebody at any time, far from the ÷1.3 asked.
- **A stored path that only helps at its first square is never used.** Stored for each square that it crosses, it serves 9 trips out of 10.
- Joining a stored path far ahead lost it at once (0.128 new searches per person per minute). The path is joined at the nearest cell in sight.
- Tables of crossroads sent people into the corners of the buildings: whoever loses sight of the next crossroads goes back to the last one, and corners
  are cut within 8 m.
- The city had buildings with their inside open to the search: the shortest way went through them. They are shut for passers-by.
- Trips given up (0.015 per person per minute) come from jams at the corners of streets, with a search for each trip as well.
- **Fewer searches do not lower the worst tick.** With 10 times fewer of them the median falls, the p99 does not: it is one long search, cut at 20,000 cells
  per tick. What stored paths really allow is a smaller cut. With 2,500 cells per tick (seed 101, 10,000 people), a path is waited for 0.35 s at p99 with
  stored paths; with a search for each trip the line never stops growing (3,261 people after five minutes).

The official runs (`results/c5`, `results/c5c`, commit a7aa7a1, seeds 1 to 5). Same bits on 1, 2 and 6 threads, nobody in a wall, the control fails as it
must. Only the stored paths pass every criterion:

| Way | Searches | Same places (1.5 allowed) | Verdict |
|---|---:|---:|---|
| stored paths | ÷9.7 | 1.15 | passes |
| behind a stranger | ÷1.06 | 1.25 | too few searches saved |
| groups | ÷1.62 | 2.05 | too few searches saved, not quite the same places |
| a field per place | 0 | 2.08 | not quite the same places |
| groups, strangers and stored paths | ÷4.7 | 2.04 | not quite the same places |
| tables of crossroads | 0 | 8.65 | other places, trips 11 % longer |
| streets at random | 0 | 11.48 | other places |

- **Together is worse than stored paths alone**: a member who loses the group searches for a way to the first one, who moves; no stored path leads there.
- The hypothesis on the fields was wrong: a field only knows eight directions, trips are 2 % longer and take
  slightly other streets.
- **The cost** (`results/c5c`, idle, 6 threads, 10,000 people): p99 of 4.75 ms with a search for each trip, 4.79 ms with stored paths, 1.53 ms with fields.
  The hypothesis "the way weighs little next to ORCA" holds for the median (0.37 ms of 1.60) and is wrong for the p99.
- **With 2,500 cells per tick** (`results/c5p`): stored paths, 1.87 ms at p99 and 0.33 s of wait at p99. With a search for each trip, 77 s of wait at the
  median. The cut must follow the size of the city: with 20,000 people the line of the first minutes is still there five minutes later (5,156 people), and
  40,000 people need 4,340 cells per tick.
- With 40,000 people and 20,000 cells per tick, a search for each trip is hopeless: 81 s of wait at the median. Stored paths: no wait, 0.1 s at p99, for 190 MB.

## 2026-12-23 — Track C4: the crowd on the graphics card

The world of steps 1 to 4 in Direct3D 11 compute shaders: count the agents per cell, prefix sum, sort by cell, update.

- **The same bits are possible.** Direct3D 11 rounds additions, subtractions and multiplications as the processor does, but leaves one unit in the last
  place for square roots and reciprocals. Both are corrected: the exact remainder (Dekker, Veltkamp) says whether the float next to the result is nearer.
  With it, the state is the one of the AVX2 version at every tick, on an NVIDIA card and on an Intel chip. Without it, 60 % of the agents differ after one tick.
- The order of the agents inside a cell changes from one run to the next (atomic counters). It does not matter: neighbors are added in the order of
  their numbers.
- **An array in the shader costs 70 times on the Intel chip.** At first each agent sorted its neighbors in an array of 32. Now it looks for the smallest number
  not added yet, again and again: 9 candidates, 3 neighbors, no array and no limit. 16,000 agents: 32 ms to 0.43 ms on the Intel chip, the same time on the
  NVIDIA card (first times, busy machine).
- Reading the positions one tick late does not help when ticks follow each other without a pause: the card has the same work to do.
- **Official times** (`results/c4c`, idle machine, ticks without a pause): 1,255,221 agents in 4 ms at p99 with the read-back, 396,644 on 6 threads, 68,889 on the
  Intel chip. The card was expected ahead from 30,000 agents on: 32,000. Beyond a million, 5 to 10 times faster was expected: 3.4 times (4 million agents:
  12.3 ms against 42.3 ms). The criterion of 4 times the agents fails, with 3.16.
- Sending and reading the whole state at every tick fits 292,253 agents, fewer than 6 threads. The corrections of the roots and the divisions cost 5 % (0.981 ms
  against 0.928 ms, median, 400,000 agents).
- **At 60 ticks/s the card goes to sleep** (`results/c4p`). Its clock falls to 210 MHz between small ticks; with the read-back, no count fits in 4 ms: 4.06 ms
  at p99 for 1,000 agents, 11.9 ms for 400,000. Read one tick late, the processor waits for nothing: 0.50 to 0.60 ms at every count. The processor is slower too
  at this pace: 5.7 ms at p99 for 400,000 agents on 6 threads, against 4.0 ms without a pause.
- The first way to keep the pace, sleeping until the next tick, was dropped: the sleep of Windows is too coarse. The program spins instead.
- The rows at 60 ticks/s in `results/c4c` come from an earlier run; their interpolated counts mean nothing, since the time does not grow with the crowd when the
  clock changes. `results/c4p` is the one to read.

## 2026-12-23 — Track C3: the same crowd in Unreal's Mass Entity

Unreal Engine 5.8.4, Shipping build. Storage, queries and threads come from Mass; the arithmetic is the header of this repository. Official times at the end of this section.

- **The bits are the ones of the AVX2 version** at every tick, on 1 and 6 threads (16,000 agents, 300 ticks, 3 seeds, `results/c3`). Two conditions: `/fp:precise` for the module, since
  a game is compiled with `/fp:fast` by default, and the neighbors added by number. Without the second one, the bits differ from the first tick.
- **Without cooked content the program does not start.** The engine reads assets of its own before any code of the project can run, even with every plugin off.
  Running earlier fails too: its types are not registered yet. Cooking an empty map takes 5 minutes.
- First times, busy machine, seed 101: the engine's hash grid is fastest with cells of 2 m, among 1 to 8 m. Reading each neighbor's position through the entity
  manager takes about half of the tick (16,000 agents, 1 thread: 15 to 18 ms, against 8 to 10 ms with the positions copied in an array). With the sorted grid of this
  project in Mass: 2.5 ms.
- **A first sweep was thrown away.** It started on an idle machine, then other programs started: medians up to twice the ones of the first run, and nothing in the
  report would have said so. The load is now checked before and after every run, and a run on a busy machine is done again: 57 times, for 285 runs kept. The medians
  of the runs of a point then differ by 1.20 times at most, and no run stands out. The sweep was paused for 40 minutes to leave the machine to
  another program. Two runs were set aside by hand and done again, from the hour alone: a script was using one core, just under the limit on the load.
- **Official times** (`results/c3c`, 6 threads, agents in 4 ms at p99): 16,763 with the hash grid of the engine, 34,406 with the positions copied, 97,646 with the sorted grid of
  this project, 361,607 for the AVX2 version. On one thread: 5,773, 9,749, 27,505 and 100,699; 32,787 for the arrays without AVX2.
- The hypothesis "5 to 10 times fewer agents than AVX2 with the hash grid" was wrong: 17 times fewer on one thread, 22 times on 6. On one thread the factors are 4.8 for the hash
  grid and the reads through the entity manager, 1.2 for the storage of Mass, 3.1 for AVX2.
- The hypothesis "with the sorted grid, within 30 % of the plain arrays" holds: 16 % fewer agents.
- The grids are filled on one thread in the three Mass versions: 0.7 ms of 3.4 with the sorted grid and 100,000 agents on 6 threads, 4.6 ms of 15.3 with 400,000.
