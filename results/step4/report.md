# Step 4: the simd version on several threads

Machine: 13th Gen Intel(R) Core(TM) i7-13650HX, 20 logical CPUs, AC power: True, CPU load before measuring: 8.6%, power mode on AC: best performance, commit 751a7f8, 2026-12-22T00:51:48. Placement tiers: 6 P-cores, one thread per core (mask 0x555); 6 P-cores and 8 E-cores, one thread per core (mask 0xff555); all 20 logical CPUs (hyperthreads too) (mask 0xfffff).

## Determinism

| Check | Result | Detail |
|---|---|---|
| compare mode, simd on 2 threads vs simd on 1, 20000 agents, every tick, field by field (300 ticks) | PASS | `IDENTICAL simd vs simd over 300 ticks, fingerprint=fc5fe692f236f605` |
| compare mode, simd on 6 threads vs simd on 1, 20000 agents, every tick, field by field (300 ticks) | PASS | `IDENTICAL simd vs simd over 300 ticks, fingerprint=fc5fe692f236f605` |
| compare mode, simd on 14 threads vs simd on 1, 20000 agents, every tick, field by field (300 ticks) | PASS | `IDENTICAL simd vs simd over 300 ticks, fingerprint=fc5fe692f236f605` |
| compare mode, simd on 20 threads vs simd on 1, 20000 agents, every tick, field by field (300 ticks) | PASS | `IDENTICAL simd vs simd over 300 ticks, fingerprint=fc5fe692f236f605` |
| compare mode, simd on 6 threads vs naive, 2000 agents at 3/m² (scalar path), every tick (200 ticks) | PASS | `IDENTICAL simd vs naive over 200 ticks, fingerprint=45058853446fe56a` |
| simd on 6 threads, 20000 agents, seed 1 run twice: fingerprint equal at every tick (600 ticks) | PASS | `final ec4fefd0ceebcade / ec4fefd0ceebcade` |
| simd on 6 threads, 20000 agents, seed 1 vs seed 2: final fingerprints differ | PASS | `final ec4fefd0ceebcade / 6556daf54f4ec31b` |
| compare mode, simd on 6 threads vs simd on 1 thread, every tick, field by field | PASS | `IDENTICAL simd vs simd over 600 ticks, fingerprint=ec4fefd0ceebcade` |
| sweep: same final fingerprint in every run, and for every thread count, at each agent count | PASS | `8 configurations x 6 agent counts` |

## Budget and speedup

Agents with p99 under 4 ms (largest measured, and interpolated crossing, log-log), and speedup of the median tick at 400,000 agents over 1 thread.

| Threads | CPUs | Largest measured under budget | Interpolated crossing | Median at 400,000 | p99 at 400,000 | Speedup | Efficiency |
|---:|---|---:|---:|---:|---:|---:|---:|
| 1 | 6 P-cores, one thread per core | 50,000 | 98,684 | 15.26 ms | 16.74 ms | 1.00 | 100% |
| 2 | 6 P-cores, one thread per core | 100,000 | 169,319 | 8.66 ms | 9.53 ms | 1.76 | 88% |
| 4 | 6 P-cores, one thread per core | 200,000 | 302,103 | 4.88 ms | 5.44 ms | 3.13 | 78% |
| 6 | 6 P-cores, one thread per core | 200,000 | 383,770 | 3.46 ms | 4.18 ms | 4.41 | 73% |
| 8 | 6 P-cores and 8 E-cores, one thread per core | 400,000 | 404,161 | 3.22 ms | 3.96 ms | 4.74 | 59% |
| 14 | 6 P-cores and 8 E-cores, one thread per core | 400,000 | 426,428 | 2.85 ms | 3.73 ms | 5.36 | 38% |
| 20 | all 20 logical CPUs (hyperthreads too) | 400,000 | 466,726 | 2.72 ms | 3.32 ms | 5.60 | 28% |
| 12 | 6 P-cores, both hyperthreads of each | 400,000 | 457,461 | 3.16 ms | 3.43 ms | 4.83 | 40% |

Measured ticks per run: 600 up to 200,000 agents, then falling as 1/n (at least 60); 5 runs per point, pooled. Full table: results/step4/summary.csv.

What changed from step 3b: a tick is three phases with a barrier between them, each split into tasks that the threads claim from a shared counter (a small job system written for this, src/sim/common/job_system.h): the counting sort of the grid (agents spread to bands of rows, then each band sorted by cell), the copy into cell order (each band copies its own slots), and the update (chunks of 1,024 slots). Each agent is computed by one thread with the 1-thread code, reading the copied state and writing its own slots (double buffering), so the state is the same bits whatever the thread count. Threads are placed by Windows inside the process affinity mask: one CPU per P-core up to 6 threads, then the E-cores too up to 14, then every logical CPU.
