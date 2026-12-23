# ThrongHandling

**How many autonomous agents can live at 60 ticks per second on one laptop, and what does each behavior layer
cost?**

A from-scratch C++20 research project: agents in a top-down 2D city, built one layer at a time, every version measured against
the same budget: **4 ms per tick for all the AI, in 99 % of the ticks**, out of the 16.7 ms of a frame.

[![80,000 agents in one city](results/figures/city.png)](results/figures/throng_30s.mp4)

*Click for the 30-second video: 80,000 agents in one city, then four ways to share a door.*

The same engine then runs [a village of 10,000 people](#a-village-that-lives) who eat, work, sleep and meet, each deciding for itself, and
[tell each other what they saw](#they-talk), [trade](#they-trade) and [notice thieves](#they-look-around), then [ten such villages, 100,000 people](#100000-people).
The first crowd also runs on [the graphics card](#on-the-graphics-card) and in [Unreal's Mass Entity](#in-unreals-mass-entity), with the same bits.

**Contents:** [Results](#results) · [What came out of it](#what-came-out-of-it) · [Limits](#limits) · [Finding the way](#finding-the-way) · [Avoiding each other](#avoiding-each-other) · [A village that lives](#a-village-that-lives) · [They talk](#they-talk) · [They trade](#they-trade) · [They look around](#they-look-around) · [100,000 people](#100000-people) · [Passers-by](#passers-by) · [On the graphics card](#on-the-graphics-card) · [In Unreal's Mass Entity](#in-unreals-mass-entity) · [How it works](#how-it-works) ·
[Same bits everywhere](#same-bits-everywhere) · [Build and run](#build-and-run) · [Web page](#web-page) ·
[Reproduce the measurements](#reproduce-the-measurements) · [Repository](#repository)

## Results

![Agents in the budget, version by version](results/figures/agents_in_budget.png)

| Version | What changes | 1 thread | 6 threads |
|---|---|---:|---:|
| Naive | one object per agent, every pair tested | 1,575 | |
| Uniform grid | only the nearby agents are tested | 20,223 | |
| Structure of arrays | agents stored side by side, in the order of the cells | 32,479 | |
| AVX2 | eight at a time | 106,872 | |
| Threads | hand-written job system | 98,684 | 383,770 |
| City | walls, ten destinations, flow fields | 42,841 | 173,345 |
| City, ORCA | agents avoid each other, routes avoid the crowd | 2,535 | 11,967 |
| City, ORCA, levels of detail | less thought far from the camera | 8,743 | 128,926 |

Agents whose p99 tick time is 4 ms, interpolated between the counts measured, at 0.25 agents per m², on an idle Core i7-13650HX
laptop. The first five rows compute the same state **bit for bit** at every tick; so does each version of the city on 1, 2 and 6
threads. Tests check it.

Limits:
- The target set after the naive version was 400,000 agents on 6 threads, without walls. The result is 4 % short ([report](results/step4/report.md)).
- With levels of detail, only about 1,250 agents avoid each other at every tick. Against the full simulation, arrivals and useful
  speed drop by 7 % and 6 % ([report](results/step7/report.md)). This was measured with 20,000 agents, not at the size of the last row, where routes also
  react more slowly to the crowd.
- 80,000 is the largest count measured under the budget in the last row; the next one, 160,000, is over it (4.55 ms).
- One kind of city, and a camera that does not move.

## What came out of it

- **Memory order first, then width.** The grid gives 13 times more agents, contiguous arrays 1.6 times more, AVX2 3.3 times more.
- **Good avoidance is the expensive layer.** ORCA costs about 10 times the simple separation, and [jams the city](#avoiding-each-other) unless the routes
  avoid the crowd too.
- **An agent that nobody sees can ignore the others.** Deciding every 4 ticks beyond 40 m, and following the route without
  avoidance beyond 80 m, fits 10 times more agents. Still avoiding, but only every 16 ticks,
  was worse: 14 % fewer arrivals. [A village far away](#100000-people) needs no bodies at all.
- **The p99 finds what the median hides.** One tick in 15 counted the crowd on a single thread. The median never showed it; sharing
  that work between threads took the last row from 50,654 to 128,926 agents, without changing one bit.
- **Deciding is cheap, finding what to decide between is not.** In [the village](#a-village-that-lives), listing the places one could go to costs four times the
  most expensive decision.
- **With a limit on the work, the order decides.** The same 1,000 [rays per tick](#they-look-around) miss 0.02 % of the thieves far from the player, or 79 % of them.
- **The search for neighbors makes the difference in an engine too.** [Mass Entity](#in-unreals-mass-entity) stores the crowd for 16 % fewer agents; its hash
  grid then divides them by 4.8.
- **The graphics card fits 3.2 times more agents than 6 threads**, as long as [nobody waits for its answer](#on-the-graphics-card) at the pace of a game.

## Limits

These hold for the whole project; each section adds its own.

- One machine. Costs are measured while it is idle; a real game shares its caches and memory with everything else.
- Each layer was measured in its own world: open ground, city or village. The times of two sections cannot be added.
- Costs come from one seed, behavior from five in most sections.
- The world is flat and seen from above; people are disks.
- Some criteria failed, and are reported as failed: the door used both ways, steady prices, 4 times the agents on the graphics card.

## Finding the way

Everyone in the city walks to a place through streets and doors. What does a route cost, and does everybody get one in time?

![Cost of one path request](results/figures/step5_request_cost.png)

| 20,000 agents, ten places, at most 20,000 cells searched per tick | A* | HPA* | Flow field |
|---|---:|---:|---:|
| Everybody asks at once: wait, p99 | half still waiting after 30 s | 9.8 s | 0.6 s |
| After that: wait, median | 40 s | under one tick | none |
| Agents in the budget, 6 threads | not measured | at least 40,000 | 173,345 |

- **For a few places, one field each.** A field costs as much as 12 A* routes in the largest city, but everyone who goes there shares it: an agent only reads the
  direction written in its cell.
- **The price of fields grows with the places.** With 100 of them, the first wait goes from 0.6 to 6.1 s. HPA* does not care: 10 s at first with 1, 10 or
  100 places, then an answer within a tick.
- **HPA* is 18 times faster than A*** in the largest city, and its paths are 2.7 % longer on average. It prepares a map of the crossings between squares of 16 cells, once, in 0.7 s.
- **The limit counts cells, not milliseconds**, so a route arrives at the same tick on every machine. The tests compare the paths with a plain Dijkstra, and check that
  nobody walks through a wall.

Full reports: [one request](results/step5/report.md), [agents in the budget](results/step5b/report.md).

Limits: walls never move, so nothing prepared is ever redone. Here agents only push each other away, and give up a route in a crowd about as often as they finish one: the
subject of the next section.

Read before writing this part: A. Botea, M. Müller and J. Schaeffer, *Near Optimal Hierarchical Path-Finding* (2004).

## Avoiding each other

Pushing the neighbors away is cheap, but in a crowd people end up walking through each other. What do the methods that respect bodies cost, and do they still get through a door?

[![Four methods at the same door](results/figures/step6_door.png)](results/figures/step6_door.mp4)

*Click for the video: two groups of 150 swap rooms through a door 2 m wide. Red overlaps somebody by more than 5 cm.*

| Door used both ways | Separation | RVO | ORCA | ORCA, one group at a time |
|---|---:|---:|---:|---:|
| Arrived after 120 s | 95.7 % | 1.3 % | 53.0 % | **100 %** |
| Depth of the overlaps, p99 (50 cm: same point) | 47.8 cm | 14.6 cm | 0.3 cm | **0.6 cm** |
| Time per agent and tick | 220 ns | 3,830 ns | 1,924 ns | 1,364 ns |

- **ORCA keeps bodies apart and is the best of the three.** Through a door used one way it is even faster than separation: 5.4 agents per second against 3.0.
- **But it has no idea of giving way.** Two crowds that meet in a door block each other. Keeping to the right changes nothing (54 % arrived); letting one group through at a
  time clears the jam ([full report](results/step6/report.md)).
- **A dense city jams in the same way.** With 20,000 agents at 0.25 per m², ORCA alone gives up 3.3 times more routes than separation. With flow fields rebuilt around the
  crowd, it gives up half as many as separation, for 86 % more arrivals ([full report](results/step6d/report.md)).
- **In a thin crowd it needs no help**: at 0.05 agents per m², 6 times fewer routes given up than with separation.

Limits: one door, and a rule that knows every agent around it; the city does without this rule. A few deep overlaps remain with ORCA, 37 cm at worst, when 200 agents cross in the
middle of a circle.

Written from the papers: J. van den Berg, S. J. Guy, M. Lin and D. Manocha, *Reciprocal n-Body Collision Avoidance* (ISRR 2009); J. van den Berg, M. Lin and D. Manocha,
*Reciprocal Velocity Obstacles for Real-Time Multi-Agent Navigation* (ICRA 2008).

## A village that lives

Moving is half of the question. Can 10,000 people also decide their whole day in the same 4 ms, and which way of deciding is the
easiest to change?

[![A day in the village](results/figures/village_day.png)](results/figures/village_day.mp4)

*Click for the video: 24 hours in 40 seconds. Blue works, orange eats, green is with others, white washes, light gray walks.*

Everyone has needs (hunger, sleep, company, washing) and working hours. Beds, workplaces, tables and washstands say what they offer
and have a limited number of places, reserved before walking there. A day lasts 48 minutes. Three classic architectures get exactly
the same information and were judged on the same criteria, each fixed before its first run, on five villages:

| | State machine | Behavior tree | Utility AI |
|---|---:|---:|---:|
| Sleep 6 h or more (95 % of people required) | 97.3 % | 97.3 % | 99.0 % |
| At work for 80 % of their hours (90 % required) | 97.3 % | 97.3 % | 97.4 % |
| Actions given up without cause, per person (1 allowed) | 0.93 | 0.93 | 0.72 |
| Time of one decision | 14 ns | 37 ns | 35 ns |
| Tick with everything, p99, 6 threads (4 ms allowed) | 0.81 ms | 0.84 ms | 0.89 ms |
| Lines changed to add the need to wash | 11 | 11 | 3 |
| Corrections needed after that | 2 | 2 | 0 |

The first three rows are the worst of the five villages, with the levels of detail whose cost is given below them; the
[full report](results/b1g/report.md) has the eight criteria, and [another one](results/b1e/report.md) the times.

- **The choice of the architecture is not where the time goes.** Finding the places one could go to costs 140 ns, about four times the
  most expensive decision. So it can be chosen for how easy it is to change.
- **The utility AI took a new need without a correction**, because its score already weighs distance and urgency. The two others sent
  people home to wash during the lunch break, then across the village, and each case had to be seen, then forbidden by a rule.
- **Sticking to a choice is harder than choosing.** The first versions gave up 2 to 6 actions per person and per day: people left for work,
  found they were early, and turned back.
- **Working hours have to be spread.** If everyone starts at 8:00, nearly the whole village walks at once and only 63 % of people are at
  work for 80 % of their hours (tried with the state machine).
- The same village with people who choose at random fails, as it must: 0.2 % of them work their hours.

Limits: one new need, added by the author of the three architectures; the utility AI needed its weights tuned beforehand, which the
count of lines leaves out. Costs come from one village.

### They talk

Things happen in the village: fights, thefts, accidents, births, songs. Can its people tell each other about them, without ever saying
what they could not know, and what does it cost?

[![One piece of news, from mouth to mouth](results/figures/news.png)](results/figures/news.mp4)

*Click for the video: one accident, seen by 432 people at once, known by 998 at night. It is the best known event of that day.*

```
Nora Harrow (mason) and Esther Brandt (potter), who had never talked, 18:13, in a house
  Nora: Is this place free? I am Nora, and I talk a lot.
  Esther: Good to meet you. Everybody calls me Esther.
  Nora: They say Oscar Dahl hurt an elbow a few hours ago.
  Esther: I count my fingers every evening.
  Nora: Nadia West called Cora Fischer all sorts of names a few hours ago. I was there. I learned some words.
  Esther: Which one started it, I wonder.
  Nora: Nice to meet you, Esther.
```

Nora only heard of the accident, and saw the quarrel: the words follow what she remembers. Each person keeps up to 16 events, and who told
them. A line is chosen by the most precise of 158 hand-written rules that fits the facts of the moment.

- **No false line out of 528,917 about an event**, over five villages and one day each. A separate checker, which never reads the memories, works
  out who could know what; it does catch people who know everything, and a single false memory slipped into one head
  ([full report](results/b3c/report.md)).
- **It costs almost nothing**: 0.016 ms per tick at p99 on 6 threads for 10,000 people, out of the 4 ms ([full report](results/b3d/report.md)).
- **Trying every rule is fast enough.** Finding a line with bit sets takes 0.5 µs among 10,000 rules, 130 times less than trying them all
  ([full report](results/b3a/report.md)), but nobody can see the difference with 158.
- **How far news goes does not depend on the size of the village, but on what else there is to tell.** After two days, half of the events are
  known by 79 people or fewer out of 1,500, by 87 out of 10,000. With 25 times fewer events in the village of 10,000, it is 778
  ([full report](results/b4/report.md)).
- **An epidemic model with two numbers per kind of event predicts it** within 16 %, on villages that it was not tuned on. If one telling
  in 20 gets a detail wrong, the fifth person in the chain has it right 79 % of the time.

![How far news goes](results/figures/b4_reach.png)

With `--talk`, a click on someone in the window shows what they know, and who told them, back to the one who saw it.

Limits: the 615 texts were written by hand and checked for truth, not for style; nobody lies. People get details wrong only in the study of
how far news goes.

### They trade

Ten villages work, eat three meals a day and send caravans to each other for 100 days. Nobody sets the prices: merchants look at their stock and
their purse, people go to the trades that pay better. Does it hold?

![Prices over 100 days](results/figures/b5_prices.png)

- **It feeds everybody, nearly**: 99.975 % of the meals on the worst of five seeds. With fixed prices instead, between 91.4 and 99.9 %, and people go for
  days without eating.
- **Nothing comes from nowhere**: every coin and every good is counted at each hour of the village, 53,516 times, and one forged coin is caught.
- **Caravans divide the price gap between villages by two to three**, and a village whose harvest is halved for ten days is back to its bread price
  20 days later.
- **The first rules all collapsed** after about 60 days, with up to 85 % of the meals missed: prices that only follow the stock answer too late.
  What saved them is dull: a merchant who runs out of money pays less. [The journal](docs/journal.md) has the seven failures.
- It costs 0.022 ms per tick at p99 on 6 threads for 100,000 people ([full report](results/b5c/report.md)).

Two of the seven criteria fail ([full report](results/b5/report.md)): one price in five still drifts by more than 25 % between days 11 to 30 and the last 20, and
somebody missed seven meals in a row, for six allowed.

Limits: over 100 days people follow a standard day; a shorter run, 30 days, uses the hours of the simulated villages. Nobody dies, nobody moves
to another village.

Read before writing this part: J. Doran and I. Parberry, [*Emergent Economies for Role Playing Games*](https://ianparberry.com/pubs/econ.pdf) (2010);
Z. B. Simpson, *The In-game Economics of Ultima Online* (1999).

### They look around

A hundred thieves walk through the village. Who sees them? Within 20 m, 60 degrees on each side, no wall in between: one ray for each pair, and about
9,000 pairs per tick. A game caps the rays; the order in which they are spent then decides who is blind.

![Rays](results/figures/b2_rays.png)

- **1,000 rays per tick are enough if the most urgent pair goes first**: 0.05 s to notice near the player, 0.40 s elsewhere (p95). Of those who had a
  thief in plain sight for half a second, nobody near the player and 0.02 % elsewhere never noticed.
- **The obvious order is the wrong one.** Pairs nearest to the player first: people behind a wall near the player ask again at every tick, and in the
  rest of the village 79 % of the thieves are never seen.
- **Nobody notices what they could not see or hear**: 59 million notices compared with a separate check that tries every pair.
- It costs 0.36 ms at p99 on 6 threads for 10,000 people, 0.76 ms on one ([full report](results/b2c/report.md)). On 6 threads, casting every ray
  costs the same: a ray is short, the time goes in finding who could see whom. The cap only pays on one thread: 0.76 ms instead of 1.11.

Limits: people look where they walk; noticing a thief changes nobody's day; the number of rays is right for 100 thieves, with 500 of them a tenth of
those far from the player go unseen ([full report](results/b2/report.md)).

Read before writing this part: T. Leonard, *Building an AI Sensory System: Examining the Design of Thief: The Dark Project* (Gamasutra, 2003);
J. Amanatides and A. Woo, *A Fast Voxel Traversal Algorithm for Ray Tracing* (1987).

### 100,000 people

A player sees one village at a time. Far from them, a village keeps its decisions, needs and reservations, but its people have no body: a trip is an
hour of arrival.

![Ticks of ten villages](results/figures/c1_world.png)

- **Ten times the people, 1.6 times the time**: 0.54 ms at p99 on 6 threads, against 0.33 ms for one village alone. With bodies everywhere, 2.43 ms.
- **It is the same day.** A village that nobody ever watches passes the same eight criteria, and the median person spends their hours within 2.6 % of the
  full simulation ([full report](results/c1/report.md)).
- **No hitch when the player arrives**: at most 1.77 ms for a tick where 10,000 people get their bodies back ([full report](results/c1c/report.md)).
- **The whole world fits in 17 MB**, 50 bytes per person plus the maps. Loaded again, on another number of threads, it goes on with the same bits until
  the end of the day ([full report](results/c2/report.md)).

Limits: on one thread the p99 fits (1.98 ms), but the longest tick does not (4.91 ms). The player always takes the same loop, at 20 m/s. Without bodies nobody can be in the way of
others, so a village far away knows no jams.

### Passers-by

A street needs people who go somewhere, not people who each deserve the shortest path. Seven ways to search less, against one search for each trip:
10,000 people, 100 places, five cities.

[![Passers-by](results/figures/strolls.png)](results/figures/strolls.mp4)

*Click for the video. Orange walks in a group, blue follows a stranger, light gray walks alone.*

| | Searches | Same places as with searches (1.5 allowed) |
|---|---:|---:|
| **Paths found before, stored** | **9.7 times fewer** | **1.15** |
| Behind a stranger for a while | 1.06 times fewer | 1.25 |
| Groups of 2 to 5 | 1.6 times fewer | 2.05 |
| Groups, strangers and stored paths | 4.7 times fewer | 2.04 |
| A flow field for each place | none | 2.08 |
| A table of crossroads | none | 8.65 |
| A street at random | none | 11.48 |

*1 is what separates two draws of the trips in the same city.*

- **Only stored paths pass every criterion** ([full report](results/c5/report.md)). Together with groups they do worse: someone who loses their group
  searches for a way to a person who moves, and no stored path leads there.
- **Fewer searches do not shorten the worst tick**: 4.79 ms at p99 instead of 4.75. One long search is enough to fill a tick up to its limit, 20,000 cells.
- **They allow a lower limit.** With 2,500 cells per tick, 1.87 ms at p99 on 6 threads, and a path waited for 0.33 s at p99. With a search for each trip,
  the wait goes beyond a minute ([full report](results/c5p/report.md)). The limit must grow with the city: this one is too low for 20,000 people.

Limits: groups and strangers miss the savings asked before the first run (2 and 1.3 times); in this crowd, 2 was the best case for groups. The video shows the
mix of the three, which is not the best of them.

Read before writing this part: G. Pentheny, *Advanced Techniques for Robust, Efficient Crowds* (Game AI Pro 2, 2015); F. Cournoyer, *Massive Crowd on
Assassin's Creed Unity: AI Recycling* (GDC 2015); *Helping It All Emerge: Managing Crowd AI in Watch Dogs 2* (GDC 2017).

## On the graphics card

The open ground of the first rows of [Results](#results), in Direct3D 11 compute shaders. The state is **bit for bit** the one of the AVX2 version at every
tick, on an NVIDIA card and on an Intel chip ([report](results/c4/report.md), made on the NVIDIA one).

![The same crowd on the processor and on the graphics card](results/figures/c4_gpu.png)

| Agents whose p99 is 4 ms, one tick right after the other | |
|---|---:|
| Processor, 1 thread | 99,182 |
| Processor, 6 threads | 396,644 |
| **RTX 4060 Laptop, positions and velocities read back** | **1,255,221** |
| RTX 4060 Laptop, whole state sent and read back | 292,253 |
| Intel UHD, chip inside the processor, positions and velocities read back | 68,889 |

- **The card wins from 32,000 agents on, by 3.2 times in the budget** ([full report](results/c4c/report.md)). The target set before the first run was 4 times: missed.
- **Transfers decide.** If the processor must send the whole state and read it back at every tick, the card loses to 6 threads.
- **At the pace of a game, waiting for the card is a bad idea.** With one tick every 1/60 s and nothing else to do, the card slows down, to 210 MHz for a small
  crowd. Waiting for its answer takes more than 4 ms at p99 at every count measured, even with 1,000 agents.
- **Reading the tick before solves it**: about 0.5 ms at p99 for the processor, up to 1.6 million agents, for positions 1/60 s old
  ([full report](results/c4p/report.md)). The card still works 5 ms per tick for the largest crowds.

Limits: open ground only, without paths, walls or ORCA. Nothing was drawn during the measurements; a real game would keep the card awake, but would also share it.

## In Unreal's Mass Entity

The same open ground, stored and updated by the crowd system of Unreal Engine 5.8. The arithmetic is the header of this repository, so the state is again
**bit for bit** the one of the AVX2 version ([report](results/c3/report.md)): the times compare the same work.

![The same crowd with and without Unreal's Mass Entity](results/figures/c3_mass.png)

| Agents whose p99 is 4 ms | 1 thread | 6 threads |
|---|---:|---:|
| Mass, neighbors by the hash grid of the engine | 5,773 | 16,763 |
| The same, positions copied in an array first | 9,749 | 34,406 |
| Mass, neighbors by the sorted grid of this project | 27,505 | 97,646 |
| No engine, one neighbor at a time | 32,787 | |
| **No engine, AVX2** | **100,699** | **361,607** |

- **Storing the crowd in Mass costs little**: on one thread, 16 % fewer agents than plain arrays with the same grid and the same arithmetic. Mass also cuts the work
  in chunks and shares it between threads: 3.6 times more agents on 6 threads, as without the engine.
- **The search for neighbors decides.** With the hash grid of the engine's own avoidance, 4.8 times fewer agents than with the sorted grid, on one thread. Part of
  it is reading each neighbor's position through the entity manager: copying the positions first fits 1.7 times more agents, 2.1 times on 6 threads.
- **The engine does not give the same bits by itself.** It needs strict floating-point rules, and the neighbors added in the order of their numbers.

All versions were measured in the same sweep ([full report](results/c3c/report.md)), which is why the AVX2 row is not exactly the one of [Results](#results). Limits: open ground
only, no window, no map, and none of Mass's own levels of detail or ready-made behaviors. The Mass versions add one neighbor at a time; AVX2 inside Mass was not tried.

## How it works

The simulation advances by fixed steps of 1/60 s. It knows nothing of the window: drawing is never timed with the AI. One tick of
the full city goes through these stages:

1. **Crowd count**, every 15 ticks: how many agents stand in each cell of 1 m, and which way they walk.
2. **Routes.** One flow field per destination gives every cell the direction of the shortest way. The fields are rebuilt in turn,
   for ever, with an extra cost where the crowd is dense or walks the other way. The work per tick is limited by a number of
   cells, never by a time.
3. **Sort.** Agents are put in the order of the cells they stand in, so that neighbors in the city are neighbors in memory.
4. **Update**, in small tasks shared between the threads. Each agent reads its direction, looks at the agents around it, chooses a
   velocity with ORCA, then moves without going through walls. All threads read the state of the previous tick and each writes only
   its own agents.
5. **Events**, on one thread, in the order of the agent numbers: arrivals, routes given up, new destinations.

| Layer | What it does | Where |
|---|---|---|
| Spatial grid | finds the neighbors, rebuilt every tick by counting sort | `src/sim/common/uniform_grid.*` |
| Job system | tasks and barriers, written by hand | `src/sim/common/job_system.*` |
| Paths | A*, HPA*, flow fields, crowd map | `src/sim/nav/` |
| Avoidance | separation, RVO, ORCA | `src/sim/avoid/` |
| City | all of the above together, scalar and AVX2 | `src/sim/city/` |
| Passers-by | eight ways to know where to go, most of them without a search | `src/sim/city/stroll_sim.*` |
| Village | needs, objects, reservations, three ways to decide, conversations, trade, villages without bodies, saves | `src/sim/village/` |
| Levels of detail | every tick, every 4 ticks, or without the others, by distance | `src/sim/city/lod.h` |
| Graphics card | the open ground in Direct3D 11 compute shaders, a program of its own | `src/gpu/` |

No AI library is used: grid, paths, avoidance and job system are written here, from the papers cited in the code.

## Same bits everywhere

An optimization that changes the result proves nothing. Every version is therefore compared with a simpler one:

- the state of every agent is hashed at every tick, from the raw bits of its fields, in the order of the agent numbers;
- a random number depends only on the seed, the agent, the tick and its use, so the order of the updates cannot change it;
- sums over neighbors are done in the order of the agent numbers; no fused or reordered floating-point operations;
- limits per tick count units of work, never milliseconds.

The same fingerprints come out on 1, 2 and 6 threads, with and without AVX2, and in WebAssembly. The full rules are in
[docs/steps.md](docs/steps.md#determinism).

## Build and run

You need Windows, CMake ≥ 3.25 and Visual Studio 2022 (C++ tools), and a processor with AVX2. raylib and doctest are downloaded at
fixed versions during the first configuration. The simulation itself contains no Windows code.

```
cmake --preset vs2022
cmake --build --preset release
ctest --preset release
```

The program is `build/vs2022/bin/Release/throng.exe` (and `throng_gpu.exe`, for the crowd on the graphics card). Without `--headless` it opens a window:

```
throng --impl city-flow-orca-simd --crowd-routes --agents 5000 --threads 4       # the city: ORCA, routes that avoid the crowd
throng --impl city-flow-orca-simd --crowd-routes --agents 40000 --threads 6 --lod-near 40 --lod-middle 80 --lod-far 80
throng --impl avoid-orca --scene door-both-ways --agents 300                     # two groups, one door
throng --impl village-utility --agents 10000 --threads 6 --lod-near 40 --lod-middle 80 --lod-far 80 --talk --start-tick 100000   # click on someone
throng --impl naive --agents 1000                                                # where it started
```

With `--headless` it measures:

```
throng --headless --impl simd --agents 100000 --threads 6 --ticks 600             # median, p95, p99 and maximum of the tick
throng --headless --impl grid --compare-with naive --agents 2000                  # same state? first difference, if any
throng --headless --nav-bench hpa --agents 160000 --requests 200                  # cost of one path request
throng --headless --impl village-utility --village-report --agents 10000 --threads 6  # a day in the village, a few minutes
```

`throng --help` lists every option.

## Web page

The city also runs in a browser, in WebAssembly and on one thread. The page lets one choose the number of agents, switch the levels
of detail, pause, move and zoom. It needs [Emscripten](https://emscripten.org) (tested with 7.0.5) and Ninja:

```
emcmake cmake -S . -B build/web -G Ninja -DCMAKE_BUILD_TYPE=Release -DPLATFORM=Web -DTHRONG_BUILD_TESTS=OFF
cmake --build build/web --target throng_web
python -m http.server --directory build/web/bin        # then open http://localhost:8000
```

**To publish it**, copy these three files, side by side, to any static host. They weigh 400 KB together:

| File | Content |
|---|---|
| `index.html` | the page: texts, controls and style |
| `index.js` | loader written by Emscripten |
| `index.wasm` | the simulation and its drawing |

- Paths are relative, so the page works from a subfolder, such as `https://<user>.github.io/<repository>/`.
- No special HTTP header is needed, because it uses one thread. It cannot be opened from the disk (`file://`): browsers refuse to
  load WebAssembly that way.
- The browser must support WebAssembly SIMD and WebGL.
- To put it inside another page: `<iframe src="…/index.html" width="100%" height="640" title="ThrongHandling"></iframe>`.
- Texts and style are in `src/web/page.html`, the program in `src/web/main.cpp`.

The times shown in the page are those of the visitor's browser; the results above come from the native program.

`tools/web_check.py` checks that WebAssembly computes the same state as the native program. It needs a build that runs in Node:

```
emcmake cmake -S . -B build/web-headless -G Ninja -DCMAKE_BUILD_TYPE=Release -DTHRONG_BUILD_APP=OFF -DTHRONG_BUILD_TESTS=OFF "-DCMAKE_EXE_LINKER_FLAGS=-sALLOW_MEMORY_GROWTH=1 -sNODERAWFS=1 -sSTACK_SIZE=1MB"
cmake --build build/web-headless
python tools/web_check.py
```

## Reproduce the measurements

One command builds, tests, measures and draws everything. It takes hours, and needs Python 3 with `matplotlib`, `numpy` and
`pillow`, and `ffmpeg` for the videos:

```
python tools/run_all.py                      # everything
python tools/run_all.py --steps 6d,7         # some steps only
python tools/run_all.py --quick --allow-busy # short check of the pipeline, not a result
```

It refuses to measure on battery or when the processor is already busy (more than 10 %). Times are given as median and p99 over
several runs; the machine, its load and the commit are stored next to each result. [docs/measurement.md](docs/measurement.md) has the
rules. The steps `c3` and `c3c` need Unreal Engine 5.8 ([how to build](engine/unreal/README.md)) and are skipped without it.

## Repository

| Folder | Content |
|---|---|
| `src/core` | vectors, random numbers, fingerprint, statistics |
| `src/sim` | every version of the simulation; no window, no system code |
| `src/bench` | the headless program that measures |
| `src/gpu` | the crowd on the graphics card, with its own program that measures |
| `engine/unreal` | the open ground in Unreal's Mass Entity, with [the same bits](results/c3/report.md) and [its times](results/c3c/report.md) |
| `src/app`, `src/web` | the window and the web page |
| `data` | the rules and lines of the conversations |
| `tests` | doctest tests: same bits, paths, walls, avoidance, village |
| `tools` | measurements, figures, videos |
| `results` | reports, CSV and figures of every step |

- [docs/steps.md](docs/steps.md): the steps one by one, with their proof.
- [docs/journal.md](docs/journal.md): what was tried, measured and dropped, with numbers.
- [docs/measurement.md](docs/measurement.md): how things are measured.

## Reference machine

Intel Core i7-13650HX laptop (6 performance + 8 efficient cores, 20 threads, 24 MB L3), 16 GB RAM, Windows 11,
MSVC 19.44, on AC power, Windows power mode "best performance". Each result folder records the machine state
of its run.

## License

MIT. Dependencies: [raylib](https://github.com/raysan5/raylib) 6.2 (zlib, viewer only) and
[doctest](https://github.com/doctest/doctest) 2.5.3 (MIT, tests only). No third-party AI library is used.
