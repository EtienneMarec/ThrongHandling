# Track C4: at the pace of a game

Commit 8f3659e, 2026-12-23T11:02:13, 13th Gen Intel(R) Core(TM) i7-13650HX, CPU load before measuring 9.2 %. Same crowd as in [the other report](../c4c/report.md), but one tick starts every 1/60 s, and nothing else runs in between. 5 run(s) of 600 ticks, all pooled. The clock is read once, in a run of its own.

| Version | Agents | Median | p99 | Longest | Median on the card | Clock of the card | Fits in 4 ms |
|---|---:|---:|---:|---:|---:|---:|---|
| simd, 1 thread | 1,000 | 0.040 ms | 0.058 ms | 0.20 ms |  |  | yes |
| simd, 1 thread | 16,000 | 0.550 ms | 0.689 ms | 1.21 ms |  |  | yes |
| simd, 1 thread | 64,000 | 2.153 ms | 2.551 ms | 4.30 ms |  |  | yes |
| simd, 1 thread | 100,000 | 3.438 ms | 4.184 ms | 5.92 ms |  |  | no |
| simd, 6 threads | 1,000 | 0.058 ms | 0.115 ms | 0.26 ms |  |  | yes |
| simd, 6 threads | 16,000 | 0.260 ms | 0.383 ms | 0.90 ms |  |  | yes |
| simd, 6 threads | 64,000 | 0.684 ms | 0.999 ms | 4.41 ms |  |  | yes |
| simd, 6 threads | 100,000 | 0.963 ms | 1.368 ms | 2.50 ms |  |  | yes |
| simd, 6 threads | 200,000 | 1.878 ms | 2.670 ms | 3.33 ms |  |  | yes |
| simd, 6 threads | 400,000 | 4.392 ms | 5.745 ms | 6.26 ms |  |  | no |
| simd, 6 threads | 800,000 | 7.756 ms | 9.667 ms | 11.28 ms |  |  | no |
| gpu-read | 1,000 | 1.208 ms | 4.060 ms | 5.87 ms | 0.311 ms | 210 MHz | no |
| gpu-read | 16,000 | 1.579 ms | 4.282 ms | 7.01 ms | 0.527 ms | 210 MHz | no |
| gpu-read | 64,000 | 2.343 ms | 6.096 ms | 10.40 ms | 1.440 ms | 210 MHz | no |
| gpu-read | 100,000 | 3.116 ms | 7.420 ms | 10.88 ms | 2.131 ms | 210 MHz | no |
| gpu-read | 200,000 | 4.559 ms | 8.297 ms | 13.76 ms | 3.469 ms | 270 MHz | no |
| gpu-read | 400,000 | 5.801 ms | 11.915 ms | 17.91 ms | 4.861 ms | 615 MHz | no |
| gpu-read | 800,000 | 5.436 ms | 6.933 ms | 8.69 ms | 4.784 ms | 570 MHz | no |
| gpu-read | 1,600,000 | 5.548 ms | 8.298 ms | 9.21 ms | 5.258 ms | 1140 MHz | no |
| gpu-late | 1,000 | 0.169 ms | 0.527 ms | 1.83 ms | 0.311 ms | 210 MHz | yes |
| gpu-late | 16,000 | 0.192 ms | 0.599 ms | 2.27 ms | 0.526 ms | 210 MHz | yes |
| gpu-late | 64,000 | 0.165 ms | 0.524 ms | 4.03 ms | 1.440 ms | 210 MHz | yes |
| gpu-late | 100,000 | 0.177 ms | 0.499 ms | 9.36 ms | 2.130 ms | 210 MHz | yes |
| gpu-late | 200,000 | 0.176 ms | 0.497 ms | 0.82 ms | 3.489 ms | 270 MHz | yes |
| gpu-late | 400,000 | 0.162 ms | 0.525 ms | 2.37 ms | 4.848 ms | 540 MHz | yes |
| gpu-late | 800,000 | 0.171 ms | 0.560 ms | 0.73 ms | 4.785 ms | 615 MHz | yes |
| gpu-late | 1,600,000 | 0.157 ms | 0.524 ms | 1.18 ms | 5.301 ms | 1125 MHz | yes |
