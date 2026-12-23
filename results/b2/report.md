# Track B2: who sees, who hears

10,000 people with bodies, 7,200 ticks from noon, 5 seed(s). A thief is in view within 20 m, 60 degrees on each side of where one walks, without a wall in between; whoever noticed a thief remembers for 10 s. The truth is computed apart, by trying every pair at every tick. Counts, not times: valid on a busy machine. Commit 43a3b83, 2026-12-23T06:24:34.

| Check | Result | Detail |
|---|---|---|
| 1. never more rays than the budget, at any tick | PASS | 240 runs of 7,200 ticks |
| 2. nobody notices what they cannot see or hear | PASS | 59,391,541 times that somebody noticed |
| 3. reaction, 95th percentile: 0.25 s near the player, 1 s elsewhere | PASS | 0.05 s and 0.40 s on the worst seed |
| 4. in view for half a second and never noticed: none near the player, 1% elsewhere | PASS | 0 near, 0.02% elsewhere on the worst seed |
| 5. same bits on 1, 2 and 6 threads | PASS | after 300 ticks, 54 settings |
| control: with a tenth of the budget, 3 or 4 fails | PASS | 1.42 s and 1.82 s, 29.2% never noticed elsewhere |
| control: in the order of the numbers, it is worse near the player | PASS | 0.13 s, 88.3% never noticed |

Checks 3 and 4: 100 thieves, 1000 rays per tick. Shouts with that budget: heard 141,148 times, missed 0 times.

![Rays](../figures/b2_rays.png)

| Thieves | Order | Again after a wall | Rays allowed | Used, median | Used, p99 | Reaction near the player, p95 | Elsewhere, p95 | Never noticed near | Elsewhere |
|---:|---|---|---:|---:|---:|---:|---:|---:|---:|
| 20 | everything | at every tick | all | 1,768 | 2,201 | 0.00 s | 0.00 s | 0.00% | 0.00% |
| 20 | everything | when one has moved | all | 1,470 | 1,808 | 0.00 s | 0.00 s | 0.00% | 0.00% |
| 20 | deadline | when one has moved | 50 | 50 | 50 | 0.58 s | 1.00 s | 0.62% | 5.73% |
| 20 | deadline | when one has moved | 100 | 100 | 100 | 0.18 s | 0.60 s | 0.01% | 0.18% |
| 20 | deadline | when one has moved | 200 | 200 | 200 | 0.07 s | 0.45 s | 0.00% | 0.01% |
| 20 | deadline | when one has moved | 500 | 500 | 500 | 0.02 s | 0.33 s | 0.00% | 0.00% |
| 20 | deadline | when one has moved | 1000 | 1,000 | 1,000 | 0.00 s | 0.05 s | 0.00% | 0.00% |
| 20 | deadline | when one has moved | 2000 | 1,470 | 1,809 | 0.00 s | 0.02 s | 0.00% | 0.00% |
| 100 | everything | at every tick | all | 9,332 | 10,360 | 0.00 s | 0.00 s | 0.00% | 0.00% |
| 100 | everything | when one has moved | all | 7,892 | 8,856 | 0.00 s | 0.00 s | 0.00% | 0.00% |
| 100 | by id | at every tick | 50 | 50 | 50 | 3.52 s | 2.35 s | 99.46% | 99.44% |
| 100 | by id | at every tick | 100 | 100 | 100 | 1.50 s | 2.47 s | 98.99% | 98.93% |
| 100 | by id | at every tick | 200 | 200 | 200 | 3.92 s | 0.70 s | 97.87% | 97.91% |
| 100 | by id | at every tick | 500 | 500 | 500 | 0.10 s | 0.15 s | 95.22% | 94.92% |
| 100 | by id | at every tick | 1000 | 1,000 | 1,000 | 0.07 s | 0.07 s | 90.72% | 89.85% |
| 100 | by id | at every tick | 2000 | 2,000 | 2,000 | 0.05 s | 0.03 s | 81.64% | 79.75% |
| 100 | by id | when one has moved | 50 | 50 | 50 | 3.87 s | 1.98 s | 99.31% | 99.27% |
| 100 | by id | when one has moved | 100 | 100 | 100 | 3.02 s | 1.42 s | 98.66% | 98.59% |
| 100 | by id | when one has moved | 200 | 200 | 200 | 0.98 s | 0.78 s | 97.30% | 97.28% |
| 100 | by id | when one has moved | 500 | 500 | 500 | 0.25 s | 0.38 s | 93.71% | 93.32% |
| 100 | by id | when one has moved | 1000 | 1,000 | 1,000 | 0.13 s | 0.12 s | 88.30% | 86.71% |
| 100 | by id | when one has moved | 2000 | 2,000 | 2,000 | 0.08 s | 0.08 s | 75.69% | 73.73% |
| 100 | nearest | at every tick | 50 | 50 | 50 | 0.88 s | 19.67 s | 6.61% | 99.48% |
| 100 | nearest | at every tick | 100 | 100 | 100 | 0.43 s | 19.67 s | 0.06% | 99.48% |
| 100 | nearest | at every tick | 200 | 200 | 200 | 0.20 s | 19.67 s | 0.02% | 99.48% |
| 100 | nearest | at every tick | 500 | 500 | 500 | 0.08 s | 19.67 s | 0.01% | 99.47% |
| 100 | nearest | at every tick | 1000 | 1,000 | 1,000 | 0.05 s | 19.67 s | 0.00% | 94.70% |
| 100 | nearest | at every tick | 2000 | 2,000 | 2,000 | 0.03 s | 7.55 s | 0.00% | 19.07% |
| 100 | nearest | when one has moved | 50 | 50 | 50 | 0.80 s | 19.67 s | 3.72% | 99.48% |
| 100 | nearest | when one has moved | 100 | 100 | 100 | 0.40 s | 19.67 s | 0.05% | 99.48% |
| 100 | nearest | when one has moved | 200 | 200 | 200 | 0.18 s | 19.67 s | 0.02% | 99.48% |
| 100 | nearest | when one has moved | 500 | 500 | 500 | 0.07 s | 19.67 s | 0.01% | 98.32% |
| 100 | nearest | when one has moved | 1000 | 1,000 | 1,000 | 0.03 s | 48.22 s | 0.00% | 78.66% |
| 100 | nearest | when one has moved | 2000 | 2,000 | 2,000 | 0.02 s | 2.37 s | 0.00% | 5.25% |
| 100 | deadline | at every tick | 50 | 50 | 50 | 3.67 s | 4.35 s | 60.23% | 58.02% |
| 100 | deadline | at every tick | 100 | 100 | 100 | 1.72 s | 2.18 s | 32.35% | 35.47% |
| 100 | deadline | at every tick | 200 | 200 | 200 | 0.73 s | 1.10 s | 4.37% | 14.17% |
| 100 | deadline | at every tick | 500 | 500 | 500 | 0.17 s | 0.52 s | 0.00% | 0.18% |
| 100 | deadline | at every tick | 1000 | 1,000 | 1,000 | 0.07 s | 0.40 s | 0.00% | 0.01% |
| 100 | deadline | at every tick | 2000 | 2,000 | 2,000 | 0.03 s | 0.37 s | 0.00% | 0.00% |
| 100 | deadline | when one has moved | 50 | 50 | 50 | 3.05 s | 3.58 s | 54.85% | 53.27% |
| 100 | deadline | when one has moved | 100 | 100 | 100 | 1.42 s | 1.82 s | 24.54% | 29.22% |
| 100 | deadline | when one has moved | 200 | 200 | 200 | 0.58 s | 0.95 s | 0.69% | 9.75% |
| 100 | deadline | when one has moved | 500 | 500 | 500 | 0.13 s | 0.48 s | 0.00% | 0.08% |
| 100 | deadline | when one has moved | 1000 | 1,000 | 1,000 | 0.05 s | 0.40 s | 0.00% | 0.01% |
| 100 | deadline | when one has moved | 2000 | 2,000 | 2,000 | 0.03 s | 0.37 s | 0.00% | 0.00% |
| 500 | everything | at every tick | all | 47,697 | 50,789 | 0.00 s | 0.00 s | 0.00% | 0.00% |
| 500 | everything | when one has moved | all | 38,723 | 42,796 | 0.00 s | 0.00 s | 0.00% | 0.00% |
| 500 | deadline | when one has moved | 50 | 50 | 50 | 16.33 s | 20.57 s | 87.41% | 86.67% |
| 500 | deadline | when one has moved | 100 | 100 | 100 | 8.70 s | 10.55 s | 76.65% | 73.80% |
| 500 | deadline | when one has moved | 200 | 200 | 200 | 3.68 s | 4.42 s | 59.72% | 57.60% |
| 500 | deadline | when one has moved | 500 | 500 | 500 | 1.37 s | 1.77 s | 23.36% | 28.28% |
| 500 | deadline | when one has moved | 1000 | 1,000 | 1,000 | 0.55 s | 0.92 s | 0.73% | 9.61% |
| 500 | deadline | when one has moved | 2000 | 2,000 | 2,000 | 0.18 s | 0.53 s | 0.01% | 0.44% |

Orders. By id: in the order of the numbers. Nearest: first around the player, then the longest wait. Deadline: a pair should wait at most 10 ticks around the player and 30 elsewhere, the most urgent first. After a wall, the ray can wait until one of the two has moved: nothing changes before.

Reaction: from the first tick in view to the one where they notice, worst seed. Never noticed: among those in view for half a second or more, all seeds.
