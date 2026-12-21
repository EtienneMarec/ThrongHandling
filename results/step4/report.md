# Step 4: the simd version on several threads

Machine: 13th Gen Intel(R) Core(TM) i7-13650HX, 20 logical CPUs, AC power: True, CPU load before measuring: 7.1%, power mode on AC: best performance, commit c3475d2, 2026-12-21T22:12:00. Placement tiers: 6 P-cores, one thread per core (mask 0x555); 6 P-cores and 8 E-cores, one thread per core (mask 0xff555); all 20 logical CPUs (hyperthreads too) (mask 0xfffff).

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
| 1 | 6 P-cores, one thread per core | 50,000 | 90,002 | 15.27 ms | 17.79 ms | 1.00 | 100% |
| 2 | 6 P-cores, one thread per core | 100,000 | 167,318 | 8.73 ms | 9.65 ms | 1.75 | 87% |
| 4 | 6 P-cores, one thread per core | 200,000 | 290,024 | 4.89 ms | 5.69 ms | 3.12 | 78% |
| 6 | 6 P-cores, one thread per core | 200,000 | 333,684 | 3.51 ms | 4.72 ms | 4.35 | 73% |
| 8 | 6 P-cores and 8 E-cores, one thread per core | 200,000 | 296,788 | 3.68 ms | 5.70 ms | 4.15 | 52% |
| 14 | 6 P-cores and 8 E-cores, one thread per core | 200,000 | 397,508 | 2.92 ms | 4.03 ms | 5.23 | 37% |
| 20 | all 20 logical CPUs (hyperthreads too) | 400,000 | 410,364 | 3.06 ms | 3.89 ms | 4.98 | 25% |
| 12 | 6 P-cores, both hyperthreads of each | 200,000 | 355,856 | 3.18 ms | 4.41 ms | 4.80 | 40% |

Measured ticks per run: 600 up to 200,000 agents, then falling as 1/n (at least 60); 5 runs per point, pooled. Full table: results/step4/summary.csv.

What changed from step 3b: a tick is three phases with a barrier between them, each split into tasks that the threads claim from a shared counter (a small job system written for this, src/sim/common/job_system.h): the counting sort of the grid (agents spread to bands of rows, then each band sorted by cell), the copy into cell order (each band copies its own slots), and the update (chunks of 1,024 slots). Each agent is computed by one thread with the 1-thread code, reading the copied state and writing its own slots (double buffering), so the state is the same bits whatever the thread count. Threads are placed by Windows inside the process affinity mask: one CPU per P-core up to 6 threads, then the E-cores too up to 14, then every logical CPU.
