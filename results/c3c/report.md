# Track C3: what the same crowd costs in Unreal's Mass Entity

Commit 6058af0, 2026-12-23T22:54:29, 13th Gen Intel(R) Core(TM) i7-13650HX, CPU load before measuring 5.5 %. Unreal Engine 5.8.4, Shipping build, no window, no world, no map. World of steps 1 to 4, seed 1, 5 run(s), all ticks pooled.

Mass, hash grid: neighbors found by the grid of the engine's own avoidance (`THierarchicalHashGrid2D`), kept from tick to tick, and their positions read through the entity manager. Positions copied: the same grid, but the positions are read in an array filled at every tick. Mass, sorted grid: storage, queries and threads of Mass, neighbors found by the grid of this project. Index: fill the grid, on one thread. Steer: find the neighbors and add them. Move: the rest.

| Version | Agents within 4 ms at p99 (interpolated) | Largest measured that fits |
|---|---:|---:|
| soa, 1 thread | 32,787 | 32,000 |
| simd, 1 thread | 100,699 | 100,000 |
| simd, 6 threads | 361,607 | 200,000 |
| Mass, hash grid, 1 thread | 5,773 | 4,000 |
| Mass, hash grid, 6 threads | 16,763 | 16,000 |
| Mass, hash grid, positions copied, 1 thread | 9,749 | 4,000 |
| Mass, hash grid, positions copied, 6 threads | 34,406 | 32,000 |
| Mass, sorted grid, 1 thread | 27,505 | 16,000 |
| Mass, sorted grid, 6 threads | 97,646 | 64,000 |

| Version | Agents | Median | p99 | Longest | Index | Steer | Move |
|---|---:|---:|---:|---:|---:|---:|---:|
| soa, 1 thread | 1,000 | 0.102 ms | 0.120 ms | 0.306 ms |  |  |  |
| soa, 1 thread | 4,000 | 0.423 ms | 0.580 ms | 0.914 ms |  |  |  |
| soa, 1 thread | 16,000 | 1.694 ms | 2.040 ms | 3.315 ms |  |  |  |
| soa, 1 thread | 32,000 | 3.383 ms | 3.894 ms | 4.946 ms |  |  |  |
| soa, 1 thread | 64,000 | 6.933 ms | 8.366 ms | 14.432 ms |  |  |  |
| soa, 1 thread | 100,000 | 10.847 ms | 12.534 ms | 17.336 ms |  |  |  |
| soa, 1 thread | 200,000 | 21.795 ms | 23.586 ms | 26.133 ms |  |  |  |
| simd, 1 thread | 1,000 | 0.032 ms | 0.039 ms | 0.196 ms |  |  |  |
| simd, 1 thread | 4,000 | 0.125 ms | 0.171 ms | 0.333 ms |  |  |  |
| simd, 1 thread | 16,000 | 0.515 ms | 0.697 ms | 1.319 ms |  |  |  |
| simd, 1 thread | 32,000 | 1.037 ms | 1.278 ms | 2.569 ms |  |  |  |
| simd, 1 thread | 64,000 | 2.090 ms | 2.547 ms | 7.580 ms |  |  |  |
| simd, 1 thread | 100,000 | 3.370 ms | 3.971 ms | 5.689 ms |  |  |  |
| simd, 1 thread | 200,000 | 6.933 ms | 8.155 ms | 9.137 ms |  |  |  |
| simd, 6 threads | 1,000 | 0.050 ms | 0.063 ms | 0.420 ms |  |  |  |
| simd, 6 threads | 4,000 | 0.053 ms | 0.112 ms | 0.526 ms |  |  |  |
| simd, 6 threads | 16,000 | 0.129 ms | 0.325 ms | 5.095 ms |  |  |  |
| simd, 6 threads | 32,000 | 0.246 ms | 0.397 ms | 0.581 ms |  |  |  |
| simd, 6 threads | 64,000 | 0.451 ms | 0.653 ms | 0.861 ms |  |  |  |
| simd, 6 threads | 100,000 | 0.721 ms | 1.010 ms | 1.565 ms |  |  |  |
| simd, 6 threads | 200,000 | 1.449 ms | 1.936 ms | 2.701 ms |  |  |  |
| simd, 6 threads | 400,000 | 3.298 ms | 4.527 ms | 6.469 ms |  |  |  |
| Mass, hash grid, 1 thread | 1,000 | 0.488 ms | 0.634 ms | 1.093 ms | 0.006 ms | 0.455 ms | 0.028 ms |
| Mass, hash grid, 1 thread | 4,000 | 2.343 ms | 2.664 ms | 3.447 ms | 0.022 ms | 2.203 ms | 0.110 ms |
| Mass, hash grid, 1 thread | 16,000 | 10.352 ms | 12.370 ms | 14.802 ms | 0.101 ms | 9.818 ms | 0.436 ms |
| Mass, hash grid, 1 thread | 32,000 | 24.831 ms | 29.393 ms | 47.602 ms | 0.212 ms | 23.683 ms | 0.874 ms |
| Mass, hash grid, 6 threads | 1,000 | 0.491 ms | 0.651 ms | 1.975 ms | 0.006 ms | 0.457 ms | 0.028 ms |
| Mass, hash grid, 6 threads | 4,000 | 1.252 ms | 1.763 ms | 2.984 ms | 0.024 ms | 1.147 ms | 0.068 ms |
| Mass, hash grid, 6 threads | 16,000 | 3.018 ms | 3.822 ms | 4.740 ms | 0.114 ms | 2.702 ms | 0.215 ms |
| Mass, hash grid, 6 threads | 32,000 | 5.688 ms | 7.532 ms | 8.345 ms | 0.235 ms | 5.180 ms | 0.297 ms |
| Mass, hash grid, 6 threads | 64,000 | 12.582 ms | 15.527 ms | 17.606 ms | 0.469 ms | 11.653 ms | 0.502 ms |
| Mass, hash grid, 6 threads | 100,000 | 22.074 ms | 27.975 ms | 30.250 ms | 0.740 ms | 20.019 ms | 0.696 ms |
| Mass, hash grid, positions copied, 1 thread | 1,000 | 0.262 ms | 0.409 ms | 0.743 ms | 0.006 ms | 0.229 ms | 0.029 ms |
| Mass, hash grid, positions copied, 1 thread | 4,000 | 1.286 ms | 1.556 ms | 2.376 ms | 0.024 ms | 1.155 ms | 0.114 ms |
| Mass, hash grid, positions copied, 1 thread | 16,000 | 4.870 ms | 6.763 ms | 15.627 ms | 0.111 ms | 4.215 ms | 0.451 ms |
| Mass, hash grid, positions copied, 1 thread | 32,000 | 11.453 ms | 14.828 ms | 16.768 ms | 0.222 ms | 10.327 ms | 0.886 ms |
| Mass, hash grid, positions copied, 6 threads | 1,000 | 0.257 ms | 0.345 ms | 1.105 ms | 0.006 ms | 0.222 ms | 0.028 ms |
| Mass, hash grid, positions copied, 6 threads | 4,000 | 0.679 ms | 1.077 ms | 1.587 ms | 0.026 ms | 0.576 ms | 0.069 ms |
| Mass, hash grid, positions copied, 6 threads | 16,000 | 1.466 ms | 1.959 ms | 2.496 ms | 0.117 ms | 1.126 ms | 0.193 ms |
| Mass, hash grid, positions copied, 6 threads | 32,000 | 2.767 ms | 3.692 ms | 4.266 ms | 0.245 ms | 2.231 ms | 0.279 ms |
| Mass, hash grid, positions copied, 6 threads | 64,000 | 6.403 ms | 7.952 ms | 9.902 ms | 0.495 ms | 5.388 ms | 0.491 ms |
| Mass, hash grid, positions copied, 6 threads | 100,000 | 10.908 ms | 13.882 ms | 15.658 ms | 0.805 ms | 9.306 ms | 0.702 ms |
| Mass, sorted grid, 1 thread | 1,000 | 0.112 ms | 0.156 ms | 0.281 ms | 0.005 ms | 0.080 ms | 0.027 ms |
| Mass, sorted grid, 1 thread | 4,000 | 0.458 ms | 0.616 ms | 1.417 ms | 0.019 ms | 0.330 ms | 0.109 ms |
| Mass, sorted grid, 1 thread | 16,000 | 1.930 ms | 2.332 ms | 3.173 ms | 0.096 ms | 1.385 ms | 0.441 ms |
| Mass, sorted grid, 1 thread | 32,000 | 3.964 ms | 4.651 ms | 5.370 ms | 0.246 ms | 2.818 ms | 0.881 ms |
| Mass, sorted grid, 1 thread | 64,000 | 8.175 ms | 9.216 ms | 11.926 ms | 0.476 ms | 5.890 ms | 1.766 ms |
| Mass, sorted grid, 1 thread | 100,000 | 13.411 ms | 15.067 ms | 17.313 ms | 0.849 ms | 9.815 ms | 2.744 ms |
| Mass, sorted grid, 1 thread | 200,000 | 28.530 ms | 31.630 ms | 45.627 ms | 1.963 ms | 20.485 ms | 5.465 ms |
| Mass, sorted grid, 6 threads | 1,000 | 0.111 ms | 0.129 ms | 0.310 ms | 0.005 ms | 0.079 ms | 0.027 ms |
| Mass, sorted grid, 6 threads | 4,000 | 0.260 ms | 0.517 ms | 1.878 ms | 0.028 ms | 0.174 ms | 0.058 ms |
| Mass, sorted grid, 6 threads | 16,000 | 0.638 ms | 0.914 ms | 1.514 ms | 0.111 ms | 0.380 ms | 0.128 ms |
| Mass, sorted grid, 6 threads | 32,000 | 1.149 ms | 1.584 ms | 1.992 ms | 0.226 ms | 0.643 ms | 0.237 ms |
| Mass, sorted grid, 6 threads | 64,000 | 2.166 ms | 2.711 ms | 3.142 ms | 0.451 ms | 1.272 ms | 0.414 ms |
| Mass, sorted grid, 6 threads | 100,000 | 3.412 ms | 4.089 ms | 4.620 ms | 0.733 ms | 1.995 ms | 0.628 ms |
| Mass, sorted grid, 6 threads | 200,000 | 7.251 ms | 8.474 ms | 9.976 ms | 1.921 ms | 4.052 ms | 1.161 ms |
| Mass, sorted grid, 6 threads | 400,000 | 15.303 ms | 18.996 ms | 21.525 ms | 4.575 ms | 8.371 ms | 2.272 ms |

Runs done again because the machine was busy right after them: 57, for 285 kept. Points with a run that stands out all the same (docs/measurement.md), kept as they are: none. Largest gap between the medians of the runs of a point: 1.20 times.

- Same final state in every run and every version: PASS.
