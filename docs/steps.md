# The steps, in detail

What each step built, its proof and its numbers. The short version is the [README](../README.md); what was tried and dropped is in
the [journal](journal.md).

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

## Target and results

**Target** (fixed after the naive baseline, before any optimization): with the step 1 behaviors (arrive, wander,
separation), **100,000 agents on 1 thread and 400,000 agents on 6 threads**, p99 ≤ 4 ms, on the reference machine.
The naive baseline fits about 1,575 agents (idle machine, 1 thread, interpolated p99 crossing); the structure of
arrays of step 3 fits about 32,000 at 108 ns per agent. The same arrays with AVX2 (step 3b) reach the 1-thread
target: 100,000 agents at 3.31 ms median and 3.73 ms p99, about 107,000 agents at the interpolated crossing.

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

## Two groups, one door (step 6)

[![Four methods at the same door](../results/figures/step6_door.png)](../results/figures/step6_door.mp4)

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
| 8 | One-page summary, 30-second video | README, `results/figures/throng_30s.mp4`, chart of agents in the budget | done |

## Track B1: a village that lives

Can 10,000 inhabitants decide their whole day within the same 4 ms, moves included, and which architecture costs the least and is
the easiest to change? The criteria were fixed before the code.

| Part | Content | Proof | Status |
|---|---|---|---|
| B1a | Homes, workshops, taverns; 10,000 to 13,000 objects that say what they offer; reservations | no conflict on random requests, same bits on 1, 2 and 6 threads | done (tests) |
| B1b | A flow field per room, then a path inside | everyone arrives at rush hour, time blocked | done (`results/b1b`): 10,000 of 10,000 on five seeds, 3.2 % of the walking time blocked at worst |
| B1c, B1d | Needs, working hours, reservations; state machine, behavior tree, utility AI, random control | eight criteria over a day of 24 h (seven before washing), five seeds | done (`results/b1d`): the three architectures pass, the control fails |
| B1e | Cost of the decisions and of the whole tick | p99 of at most 4 ms, and 0.4 ms for the decisions | done (`results/b1e`): at most 0.89 ms on 6 threads and 3.17 ms on 1, decisions 0.056 ms at worst on 6 threads; 14 ns per decision for the state machine, 35 to 37 for the two others |
| B1f | A need added to the three, same working hours for everyone, video of a day | lines and places changed, criteria still met | done (`results/b1f`, `results/figures/village_day.mp4`): 3 lines and no correction for the utility AI, 11 lines and two corrections for the two others; if everyone starts at 8:00, 62.8 % are at work enough instead of 96.8 % |

The criteria of B1d are judged in full simulation, the costs of B1e with levels of detail. `results/b1g` joins the two: with those levels of
detail the three architectures still pass the eight criteria on the five seeds.

## Track B3: people who talk

Can the 10,000 people of the village tell each other what they saw or heard, within the same 4 ms, without ever saying what they could not
know? What does it cost to find a line when the book of rules grows from 100 to 10,000?

| Part | Content | Proof | Status |
|---|---|---|---|
| B2 | Who sees and hears what, with a budget of rays per tick | nobody notices what they cannot see; reaction under 0.25 s near the player and 1 s elsewhere; at most 0.4 ms | done (`results/b2`, `results/b2c`): 0 false notice of 59 million, 0.05 s and 0.40 s with 1,000 rays for 100 thieves; 0.36 ms at p99 on 6 threads, 0.76 ms on one |
| B3a | Rules on facts, the most precise one wins; three ways to find it | same rule on random contexts; at most 1 µs among 10,000 rules | done (`results/b3a`): same rule everywhere; 0.52 µs at worst among 10,000 rules, cold caches; trying all of the 200 rules takes 1.25 µs |
| B3b | Events, witnesses, memory, conversations | a separate checker: nobody speaks of what they could not have learned | done (`results/b3b`): 0 false line out of 44,495 about an event, five seeds; the checker catches both controls; same bits on 2, 4 and 6 threads |
| B3c | Relations, lines written by hand | most people talk, few repetitions, the day of B1 still passes | done (`results/b3c`, `results/figures/news.mp4`): 0 false line out of 528,917 about an event, five seeds; everyone talks, 38 to 41 % of the lines are about a fact, 0.3 % at most were heard in the hour before; same day as in `results/b1g` |
| B3d | Cost, a click on someone: what do you know, who told you? | at most 0.4 ms for the talking, 4 ms for the tick | done (`results/b3d`, `--talk` in the window): p99 of 0.016 ms for the talking, 0.022 ms in the worst hour, 0.79 to 0.89 ms for the whole tick |
| B4 | How far does news go, does an epidemic model predict it? | still no false line; the model within 20 % for every kind of event, on other seeds than those it is tuned on | done (`results/b4`): about 80 people after two days, in villages of 1,500 to 10,000 people; 778 with 25 times fewer events; the model is at most 16 % off |
| B5 | Villages that produce, eat, trade, and send caravans to each other | nothing created or lost, stable prices, people eat, caravans bring prices closer | done, two criteria of seven failed (`results/b5`, `results/b5c`): exact accounts, 99.975 % of the meals eaten at worst, price gap divided by two or three; but 67 prices of 300 drift by more than 25 %, and someone missed 7 meals in a row for 6 allowed; 0.022 ms at p99 |

## Track C: more people than the player can see

Can ten villages, 100,000 people, live in the same 4 ms when only the one around the player has bodies? Is it still the same day? Can it be saved?

| Part | Content | Proof | Status |
|---|---|---|---|
| C1 | Villages without bodies, which get them back when the player comes | the criteria of B1, every activity within 10 % of the full village; p99 of at most 4 ms, no longer tick when a village changes | done (`results/c1`, `results/c1c`): 2.6 % away at worst; 0.54 ms at p99 on 6 threads, 1.77 ms for the longest change |
| C2 | The whole world saved in a file, and loaded | same bits until the end of the day, at most 100 bytes per person | done (`results/c2`): six moments, 0 tick different, 47 to 50 bytes per person without the maps, 40 ms at most to make a save |
| C3 | The open ground in Unreal's Mass Entity: neighbors by the grid of the engine, or by the one of this project | same bits as the AVX2 version at every tick, on 1 and 6 threads; how many agents in 4 ms, no speed asked | bits done (`results/c3`): 0 tick different out of 300, three versions, three seeds; the control fails as it must. Times done (`results/c3c`): 97,646 agents in 4 ms on 6 threads with the grid of this project, 16,763 with the one of the engine, 361,607 without the engine |
| C4 | The open ground on the graphics card, in compute shaders | same bits as the processor; ahead of 6 threads before 200,000 agents, transfers included; 4 times their agents in 4 ms | done, one criterion of three failed (`results/c4`, `results/c4c`, `results/c4p`): same bits; ahead from 32,000 agents on; 1,255,221 agents in 4 ms, 3.16 times the ones of 6 threads; at 60 ticks/s the card slows down and must be read one tick late |
| C5 | Passers-by who do not all search for a path: groups, strangers to follow, stored paths, fields, tables, streets at random | searches divided by 2, 1.3 or 5, or none; people in the same places, trips of the same length | done (`results/c5`, `results/c5c`, `results/c5p`): stored paths pass everything, 9.7 times fewer searches; the six others fail one criterion at least; 1.87 ms at p99 for 10,000 people on 6 threads with 2,500 cells searched per tick |

## Determinism

Floats are allowed, but the order of operations is fixed, so that versions can be compared bit for bit:

- The fingerprint hashes the raw bits of every agent field, in agent-id order, at every tick.
- Random numbers are a pure function of (seed, agent id, tick, stream): no generator state, so update order,
  memory layout and thread count cannot change them.
- Neighbor contributions are summed in ascending id order; all versions share one math header.
- No `/fp:fast`, no FMA contraction, no time-based budgets (budgets count work units).
- `throng --headless --impl A --compare-with B` runs two versions in lock-step and reports the first tick, agent
  and field where they differ.
