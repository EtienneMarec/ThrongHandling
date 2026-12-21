# Step 3b: structure of arrays, one thread, AVX2

Machine: 13th Gen Intel(R) Core(TM) i7-13650HX, 20 logical CPUs, AC power: True, CPU load before measuring: 7.2%, bench pinned to CPUs 0xfff (performance cores), power mode on AC: best performance, commit 5193c45, 2026-12-21T15:08:05.

## Determinism

| Check | Result | Detail |
|---|---|---|
| compare mode, simd vs naive, 2000 agents at 0.25/m², every tick, field by field (1000 ticks) | PASS | `IDENTICAL simd vs naive over 1000 ticks, fingerprint=5d41acc5006de07f` |
| compare mode, simd vs soa, 20000 agents at 0.25/m², every tick, field by field (300 ticks) | PASS | `IDENTICAL simd vs soa over 300 ticks, fingerprint=fc5fe692f236f605` |
| compare mode, simd vs naive, 2000 agents at 0.7/m², every tick, field by field (300 ticks) | PASS | `IDENTICAL simd vs naive over 300 ticks, fingerprint=22f6dafad3b27b3f` |
| compare mode, simd vs naive, 1500 agents at 3/m², every tick, field by field (200 ticks) | PASS | `IDENTICAL simd vs naive over 200 ticks, fingerprint=3816ba81e04e9f40` |
| simd, 20000 agents, seed 1 run twice: fingerprint equal at every tick (600 ticks) | PASS | `final ec4fefd0ceebcade / ec4fefd0ceebcade` |
| simd, 20000 agents, seed 1 vs seed 2: final fingerprints differ | PASS | `final ec4fefd0ceebcade / 6556daf54f4ec31b` |
| compare mode, simd vs simd, every tick, field by field | PASS | `IDENTICAL simd vs simd over 600 ticks, fingerprint=ec4fefd0ceebcade` |
| interleaved A/B: simd and soa end in the same state at every measured agent count | PASS | `results/step3b/ab.csv` |
| sweep: same final fingerprint in every run of each agent count | PASS | `8 agent counts` |

## Budget

Largest measured agent count with p99 under 4 ms: 100000. Interpolated crossing (log-log): 106,872 agents.

Measured ticks per run: 600 up to 64,000 agents, then falling as 1/n (at least 60), as in steps 2 and 3. The 2,000-agent comparisons at 0.7 and 3 agents/m² reach the scalar path of agents with more than 8 terms.
What changed from step 3 (same grid, same cell order, same arithmetic, so the same bits): x and y in separate arrays; the distance tests run on 8 candidates of a row at once, the kept terms are packed into registers and put in id order by a fixed sorting network; the sums of 8 agents are added at once after a transpose; integrate, the random draws and the grid cell of the new position are computed for 8 agents at once. Square roots and divisions are correctly rounded in AVX2 as in scalar code and no FMA is used. The gain of each change, measured A/B, is in docs/journal.md.

## simd against soa, interleaved

Both versions on the same scenario, one tick each in turn; median of the per-pair time ratio.

| Agents | soa ns/agent | simd ns/agent | ratio simd/soa | same final state |
|---:|---:|---:|---:|---|
| 16,000 | 110.2 | 33.1 | 0.301 | yes |
| 100,000 | 110.8 | 35.8 | 0.323 | yes |
| 256,000 | 112.5 | 36.4 | 0.326 | yes |
