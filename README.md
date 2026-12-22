# ThrongHandling

**How many autonomous agents can live at 60 ticks per second on one laptop, and what does each behavior layer
cost?**

A from-scratch C++20 research project: thousands of agents in a top-down 2D city, built one layer at a time
(moving, avoiding each other, finding paths, then deciding and talking), with every version measured against a
fixed AI budget and checked for bit-identical results.

## Budget

A 60 Hz frame lasts 16.7 ms. A game gives its AI only a share of it; this project fixes that share at
**4 ms of wall time per tick for all AI layers**, rendering excluded.

- Every number is given for **1 thread** and for **6 threads** (the performance-core count of the reference
  machine; the other cores are assumed busy with rendering, physics, audio and gameplay).
- An agent count **fits the budget** when the **p99** tick time is at most 4 ms: a frame cannot afford a spike,
  so the median is not enough.
- The world keeps a constant density (0.25 agents/m²): it grows with the agent count, so each agent has the same
  amount of work at every scale.

## Done when (part A)

- One command rebuilds, tests, measures and redraws everything: `python tools/run_all.py`.
- Every optimized version produces exactly the same state as the naive version on the same scenario (same
  fingerprint at every tick), whatever the thread count.
- One chart shows, for each version, how many agents fit in the budget.
- A windowed demo reaches the target set at step 1: thousands of agents in a city with obstacles, finding their
  way and avoiding each other, never through walls.

**Target** (fixed after the naive baseline, before any optimization): with the step 1 behaviors (arrive, wander,
separation), **100,000 agents on 1 thread and 400,000 agents on 6 threads**, p99 ≤ 4 ms, on the reference machine.
The naive baseline fits about 1,575 agents (idle machine, 1 thread, interpolated p99 crossing); the structure of
arrays of step 3 fits about 32,000 at 108 ns per agent. The same arrays with AVX2 (step 3b) reach the 1-thread
target: 100,000 agents at 3.31 ms median and 3.73 ms p99, about 107,000 agents at the interpolated crossing.

![Agents in the budget, version by version](results/figures/agents_in_budget.png)

| Version (1 thread) | Agents with p99 ≤ 4 ms (interpolated) | Median ns per agent per tick |
|---|---:|---|
| 1. naive | 1,575 | 2,190 at 1,600 agents (grows with n) |
| 2. uniform grid | 20,223 | 169 at 16,000 agents, 492 at 1,024,000 |
| 3. structure of arrays | 32,479 | 108 at 16,000 agents, 123 at 1,024,000 |
| 3b. structure of arrays, AVX2 | 106,872 | 33 at 16,000 agents, 38 at 1,024,000 |

On 6 threads (step 4, the same arrays split into tasks by a hand-written job system): **383,770 agents**, 96 % of
the 400,000 target. At 400,000 agents the median fits (3.46 ms, speedup 4.41) and the p99 just misses (4.18 ms). The same
sweep on 1 thread gives 98,684 agents, just under its target of 100,000, which step 3b reached on a cool machine.

In the city (step 5b: walls, 10 destinations, separation), on 6 threads: 173,345 agents with flow fields, and at least 40,000
with HPA* (the largest count measured). On 1 thread: 42,841 and 13,914.

With agents that avoid each other (ORCA) and routes that avoid the crowd (step 6), the same budget holds 11,967 agents on 6
threads and 2,535 on 1. Levels of detail by distance (step 7) bring this to **128,926** (80,000 is the largest count measured under
the budget) and 8,743. About 1,250 of them, within 40 m of the camera, avoid each other at every tick; beyond 80 m an agent
follows its route without looking at the others. The error this makes was measured with 20,000 agents.

Reports, CSV and figures: `results/step0` to `results/step7`, `results/figures`.

## Two groups, one door (step 6)

[![Four methods at the same door](results/figures/step6_door.png)](results/figures/step6_door.mp4)

300 agents swap rooms through a door 2 m wide, same start for all four (seed 1); click for the video, 30 s. After 120 s, 95 % have
arrived with separation, whose agents walk through each other, 62 % with ORCA and 1 % with RVO, which respect the bodies and jam.
ORCA with a door that lets one group through at a time is done in 81 s. Five seeds: `results/step6/report.md`.

## Steps

| Step | Content | Proof | Status |
|---|---|---|---|
| 0 | Skeleton, headless bench, fingerprint, viewer | tests pass, CSV, same fingerprint for the same seed | done |
| 1 | Naive version: `virtual update()`, Reynolds steering, O(n²) neighbors | curve, agents in budget, target fixed | done |
| 2 | Uniform grid rebuilt by counting sort | same fingerprint as naive, curve | done (identical to naive every tick) |
| 3 | Structure of arrays, agents sorted by cell | same fingerprint, curve, memory explanation | done (identical to naive every tick) |
| 3b | Same arrays on one thread with AVX2: 8 candidates and 8 agents at a time | same fingerprint, A/B gain of each change, curve | done (identical to naive every tick; 1-thread target met) |
| 4 | Threads, double buffering, hand-written job system | same fingerprint from 1 to 20 threads, speedup curve | done (identical on 1 to 20 threads); 6 threads: 383,770 agents, 6-thread target not met |
| 5 | Obstacles and paths: A*, flow fields, HPA*, path budget per tick | never through a wall, cost per request, wait time | done (HPA* 0.53 ms per request at 1,265 m; A* cannot keep up at 20,000 agents) |
| 5b | The city on the simd arrays and the job system | same fingerprint as the scalar city, agents in budget | done (identical every tick on 1, 2 and 6 threads); 6 threads: 173,345 agents with flow fields |
| 6 | Local avoidance: separation, ORCA, RVO on three scenarios | overlaps, door throughput, stuck agents, cost | done: the three methods on four scenes (`results/step6`): ORCA is the best of the three, but like RVO it jams at a door used both ways; keeping right does not clear the jam, letting one group through at a time does. In the city (`results/step6d`), ORCA beats separation in thin crowds and jams at the density of the other steps; with flow fields that avoid the crowd it no longer jams: half the routes given up with separation, 86 % more arrivals; 11,967 agents in the budget on 6 threads |
| 7 | AI level of detail by distance | cost saved and error measured | done (`results/step7`): deciding every 4 ticks beyond 40 m, and without looking at the others beyond 80 m, keeps arrivals and useful speed within 7 % of the full simulation with 79 % fewer neighbor tests, and fits 10 times as many agents in the budget: 128,926 on 6 threads |
| 8 | One-page summary, 30-second video | | |

What was tried and dropped, with numbers: [docs/journal.md](docs/journal.md). How things are measured:
[docs/measurement.md](docs/measurement.md).

## Determinism

Floats are allowed, but the order of operations is fixed, so that versions can be compared bit for bit:

- The fingerprint hashes the raw bits of every agent field, in agent-id order, at every tick.
- Random numbers are a pure function of (seed, agent id, tick, stream): no generator state, so update order,
  memory layout and thread count cannot change them.
- Neighbor contributions are summed in ascending id order; all versions share one math header.
- No `/fp:fast`, no FMA contraction, no time-based budgets (budgets count work units).
- `throng --headless --impl A --compare-with B` runs two versions in lock-step and reports the first tick, agent
  and field where they differ.

## Build and run

Requires CMake ≥ 3.25, Visual Studio 2022 (MSVC) and Python 3 with matplotlib; ffmpeg for the video of step 6. The
simulation library has no OS-specific code.

```
cmake --preset vs2022
cmake --build --preset release
ctest --preset release

build/vs2022/bin/Release/throng --agents 1000                                      # viewer, naive version
build/vs2022/bin/Release/throng --impl drift --agents 100000                        # viewer, step 0 placeholder
build/vs2022/bin/Release/throng --headless --impl naive --agents 1000 --ticks 600  # bench: median/p95/p99/max
build/vs2022/bin/Release/throng --headless --impl grid --compare-with naive --agents 2000  # same state?
build/vs2022/bin/Release/throng --impl city-hpa --agents 5000 --destinations 10  # viewer, city with HPA* routes
build/vs2022/bin/Release/throng --headless --nav-bench hpa --agents 160000 --requests 200  # cost of one path request
build/vs2022/bin/Release/throng --impl city-flow-orca-simd --crowd-routes --agents 5000 --threads 4  # viewer, ORCA in the city
python tools/run_all.py                                              # everything, on an idle plugged-in machine
```

## Reference machine

Intel Core i7-13650HX laptop (6 performance + 8 efficient cores, 20 threads, 24 MB L3), 16 GB RAM, Windows 11,
MSVC 19.44, on AC power, Windows power mode "best performance". Each result folder records the machine state
of its run.

## License

MIT. Dependencies: [raylib](https://github.com/raysan5/raylib) 6.2 (zlib, viewer only) and
[doctest](https://github.com/doctest/doctest) 2.5.3 (MIT, tests only). No third-party AI library is used.
