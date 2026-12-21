# Step 3: structure of arrays sorted by cell

Machine: 13th Gen Intel(R) Core(TM) i7-13650HX, 20 logical CPUs, AC power: True, CPU load before measuring: 9.3%, bench pinned to CPUs 0xfff (performance cores), power mode on AC: best performance, commit c64769d, 2026-12-21T13:34:33.

## Determinism

| Check | Result | Detail |
|---|---|---|
| compare mode, soa vs naive, 2000 agents, every tick, field by field (1000 ticks) | PASS | `IDENTICAL soa vs naive over 1000 ticks, fingerprint=5d41acc5006de07f` |
| compare mode, soa vs grid, 20000 agents, every tick, field by field (300 ticks) | PASS | `IDENTICAL soa vs grid over 300 ticks, fingerprint=fc5fe692f236f605` |
| soa, 20000 agents, seed 1 run twice: fingerprint equal at every tick (600 ticks) | PASS | `final ec4fefd0ceebcade / ec4fefd0ceebcade` |
| soa, 20000 agents, seed 1 vs seed 2: final fingerprints differ | PASS | `final ec4fefd0ceebcade / 6556daf54f4ec31b` |
| compare mode, soa vs soa, every tick, field by field | PASS | `IDENTICAL soa vs soa over 600 ticks, fingerprint=ec4fefd0ceebcade` |
| sweep: same final fingerprint in every run of each agent count | PASS | `6 agent counts` |

## Budget

Largest measured agent count with p99 under 4 ms: 16000. Interpolated crossing (log-log): 32,479 agents.

Measured ticks per run: 600 up to 64,000 agents, then falling as 1/n (at least 60), as in step 2.
Why the layout matters (per agent, 1 thread). Step 2: each agent is an 80-byte heap object (vtable pointer, id, current and next state) and each of its ~10 candidates is reached through a pointer, so every candidate costs one cache line wherever its object sits; once the objects outgrow the caches, each is a miss. Step 3: one array per field, copied into cell order every tick (5 streaming passes, 36 bytes per agent); the candidates of an agent are 3 contiguous runs of 8-byte positions, mostly the same runs as for the previous agent, so they are already in cache. The total footprint is similar (about 80 bytes per agent in both); what changes is how many distinct cache lines one agent touches.

## Where the time goes (phase profile)

Fused and phase-split ticks alternate; median per phase. Shares are of the phase-split tick, so they hold on a busy machine better than the absolute times do.

| Phase | 16,000 agents: ns/agent (share) | 256,000 agents: ns/agent (share) | What |
|---|---:|---:|---|
| fused_tick | 109 (93 %) | 113 (96 %) | the real step(), for reference |
| phased_tick | 116 (100 %) | 118 (100 %) | sum of the phases below (the split adds a little) |
| sort | 4 (3 %) | 4 (3 %) | counting sort of the grid |
| gather | 2 (2 %) | 4 (3 %) | copy of every field into cell order |
| search | 68 (58 %) | 66 (56 %) | distance tests over the 3 rows, terms kept |
| sum | 15 (13 %) | 15 (13 %) | sort of each agent's terms by id, then the sum |
| integrate | 28 (24 %) | 28 (24 %) | arrive, wander, truncations, walls, new goals |
| wander_draws_probe | 3 (3 %) | 3 (3 %) | probe: the 2 wander draws alone (part of integrate) |
| distance_tests_probe | 34 (29 %) | 33 (28 %) | probe: the distance tests alone, no terms kept (part of search) |
