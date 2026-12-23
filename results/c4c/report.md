# Track C4: when the graphics card wins

Commit ad35ed9, 2026-12-23T09:48:38, 13th Gen Intel(R) Core(TM) i7-13650HX; cards: NVIDIA GeForce RTX 4060 Laptop GPU, Intel(R) UHD Graphics. CPU load before measuring 2.4 %. World of steps 1 to 4 (0.25 agents per m2), seed 1, 5 run(s) of 600 ticks up to 200,000 agents and fewer beyond (as in step 4), all ticks pooled. Time of a tick as the processor sees it, one after the other unless said.

gpu: nothing comes back, a tick is only the sending of the commands (the time of the card is in its own column). gpu-read: positions and velocities come back at once. gpu-late: the ones of the tick before (one tick after the other, it still waits for the card to finish them). gpu-both: the whole state is sent and read at every tick.

| Version | Agents within 4 ms at p99 (interpolated) | Largest measured that fits | Agents within 4 ms on the card at p99 |
|---|---:|---:|---:|
| simd, 1 thread | 99,182 | 64,000 |  |
| simd, 6 threads | 396,644 | 200,000 |  |
| gpu | - | 4,000,000 | 2,450,735 |
| gpu-read | 1,255,221 | 800,000 | 1,358,046 |
| gpu-late | 1,329,326 | 800,000 | 1,365,002 |
| gpu-both | 292,253 | 200,000 | 519,152 |
| gpu-read, no corrections | - | 400,000 | - |
| gpu-read, 60 ticks/s | - | - | 259,232 |
| gpu-late, 60 ticks/s | 329,944 | 1,600,000 | 171,028 |
| gpu-read, Intel(R) UHD Graphics | 68,889 | 64,000 | 171,474 |

| Version | Agents | Median | p99 | Longest | Median on the card | MB per tick |
|---|---:|---:|---:|---:|---:|---:|
| simd, 1 thread | 1,000 | 0.032 ms | 0.036 ms | 0.09 ms |  | 0.00 |
| simd, 1 thread | 4,000 | 0.130 ms | 0.138 ms | 0.28 ms |  | 0.00 |
| simd, 1 thread | 16,000 | 0.509 ms | 0.591 ms | 1.38 ms |  | 0.00 |
| simd, 1 thread | 32,000 | 1.037 ms | 1.287 ms | 5.83 ms |  | 0.00 |
| simd, 1 thread | 64,000 | 2.130 ms | 2.507 ms | 4.85 ms |  | 0.00 |
| simd, 1 thread | 100,000 | 3.417 ms | 4.035 ms | 13.76 ms |  | 0.00 |
| simd, 1 thread | 200,000 | 7.093 ms | 8.731 ms | 26.45 ms |  | 0.00 |
| simd, 1 thread | 400,000 | 14.721 ms | 17.098 ms | 29.37 ms |  | 0.00 |
| simd, 1 thread | 800,000 | 30.176 ms | 33.822 ms | 37.89 ms |  | 0.00 |
| simd, 6 threads | 1,000 | 0.046 ms | 0.062 ms | 0.25 ms |  | 0.00 |
| simd, 6 threads | 4,000 | 0.053 ms | 0.081 ms | 0.56 ms |  | 0.00 |
| simd, 6 threads | 16,000 | 0.130 ms | 0.212 ms | 0.35 ms |  | 0.00 |
| simd, 6 threads | 32,000 | 0.246 ms | 0.326 ms | 0.55 ms |  | 0.00 |
| simd, 6 threads | 64,000 | 0.459 ms | 0.641 ms | 1.05 ms |  | 0.00 |
| simd, 6 threads | 100,000 | 0.731 ms | 0.985 ms | 1.63 ms |  | 0.00 |
| simd, 6 threads | 200,000 | 1.468 ms | 1.931 ms | 2.64 ms |  | 0.00 |
| simd, 6 threads | 400,000 | 3.277 ms | 4.036 ms | 4.60 ms |  | 0.00 |
| simd, 6 threads | 800,000 | 7.295 ms | 8.863 ms | 9.33 ms |  | 0.00 |
| simd, 6 threads | 1,600,000 | 15.235 ms | 17.609 ms | 18.20 ms |  | 0.00 |
| simd, 6 threads | 2,400,000 | 23.385 ms | 25.088 ms | 26.34 ms |  | 0.00 |
| simd, 6 threads | 4,000,000 | 39.678 ms | 42.318 ms | 43.48 ms |  | 0.00 |
| gpu | 1,000 | 0.041 ms | 0.119 ms | 0.38 ms | 0.040 ms | 0.00 |
| gpu | 4,000 | 0.041 ms | 0.138 ms | 0.26 ms | 0.041 ms | 0.00 |
| gpu | 16,000 | 0.042 ms | 0.129 ms | 3.46 ms | 0.046 ms | 0.00 |
| gpu | 32,000 | 0.034 ms | 0.155 ms | 1.42 ms | 0.061 ms | 0.00 |
| gpu | 64,000 | 0.046 ms | 0.133 ms | 1.62 ms | 0.088 ms | 0.00 |
| gpu | 100,000 | 0.045 ms | 0.181 ms | 10.59 ms | 0.119 ms | 0.00 |
| gpu | 200,000 | 0.046 ms | 0.172 ms | 9.45 ms | 0.203 ms | 0.00 |
| gpu | 400,000 | 0.071 ms | 0.224 ms | 0.63 ms | 0.423 ms | 0.00 |
| gpu | 800,000 | 0.136 ms | 1.440 ms | 1.70 ms | 0.984 ms | 0.00 |
| gpu | 1,600,000 | 0.429 ms | 1.478 ms | 1.63 ms | 2.258 ms | 0.00 |
| gpu | 2,400,000 | 0.415 ms | 1.518 ms | 1.79 ms | 3.669 ms | 0.00 |
| gpu | 4,000,000 | 0.394 ms | 1.488 ms | 1.75 ms | 6.487 ms | 0.00 |
| gpu-read | 1,000 | 0.081 ms | 0.188 ms | 0.54 ms | 0.043 ms | 0.02 |
| gpu-read | 4,000 | 0.093 ms | 0.200 ms | 0.68 ms | 0.046 ms | 0.06 |
| gpu-read | 16,000 | 0.108 ms | 0.233 ms | 0.99 ms | 0.066 ms | 0.26 |
| gpu-read | 32,000 | 0.152 ms | 0.304 ms | 0.60 ms | 0.101 ms | 0.51 |
| gpu-read | 64,000 | 0.218 ms | 0.440 ms | 16.17 ms | 0.167 ms | 1.02 |
| gpu-read | 100,000 | 0.293 ms | 0.552 ms | 1.28 ms | 0.240 ms | 1.60 |
| gpu-read | 200,000 | 0.512 ms | 0.747 ms | 17.65 ms | 0.446 ms | 3.20 |
| gpu-read | 400,000 | 0.981 ms | 1.335 ms | 2.18 ms | 0.899 ms | 6.40 |
| gpu-read | 800,000 | 2.031 ms | 2.475 ms | 3.63 ms | 1.939 ms | 12.80 |
| gpu-read | 1,600,000 | 4.310 ms | 5.181 ms | 5.22 ms | 4.177 ms | 25.60 |
| gpu-read | 2,400,000 | 6.724 ms | 7.470 ms | 7.63 ms | 6.575 ms | 38.40 |
| gpu-read | 4,000,000 | 11.513 ms | 12.273 ms | 12.48 ms | 11.340 ms | 64.00 |
| gpu-late | 1,000 | 0.080 ms | 0.187 ms | 0.35 ms | 0.043 ms | 0.02 |
| gpu-late | 4,000 | 0.083 ms | 0.228 ms | 2.76 ms | 0.046 ms | 0.06 |
| gpu-late | 16,000 | 0.105 ms | 0.228 ms | 0.67 ms | 0.066 ms | 0.26 |
| gpu-late | 32,000 | 0.150 ms | 0.244 ms | 0.64 ms | 0.101 ms | 0.51 |
| gpu-late | 64,000 | 0.215 ms | 0.346 ms | 1.34 ms | 0.167 ms | 1.02 |
| gpu-late | 100,000 | 0.291 ms | 0.457 ms | 1.63 ms | 0.241 ms | 1.60 |
| gpu-late | 200,000 | 0.514 ms | 0.708 ms | 1.41 ms | 0.445 ms | 3.20 |
| gpu-late | 400,000 | 0.977 ms | 1.338 ms | 4.39 ms | 0.900 ms | 6.40 |
| gpu-late | 800,000 | 2.029 ms | 2.410 ms | 2.81 ms | 1.939 ms | 12.80 |
| gpu-late | 1,600,000 | 4.290 ms | 4.813 ms | 5.26 ms | 4.179 ms | 25.60 |
| gpu-late | 2,400,000 | 6.727 ms | 7.445 ms | 8.28 ms | 6.573 ms | 38.40 |
| gpu-late | 4,000,000 | 11.504 ms | 12.333 ms | 12.38 ms | 11.341 ms | 64.00 |
| gpu-both | 1,000 | 0.099 ms | 0.193 ms | 0.97 ms | 0.051 ms | 0.06 |
| gpu-both | 4,000 | 0.123 ms | 0.221 ms | 0.46 ms | 0.068 ms | 0.26 |
| gpu-both | 16,000 | 0.231 ms | 0.393 ms | 0.82 ms | 0.143 ms | 1.02 |
| gpu-both | 32,000 | 0.368 ms | 0.616 ms | 1.74 ms | 0.241 ms | 2.05 |
| gpu-both | 64,000 | 0.644 ms | 0.878 ms | 1.87 ms | 0.436 ms | 4.10 |
| gpu-both | 100,000 | 1.174 ms | 1.781 ms | 14.00 ms | 0.659 ms | 6.40 |
| gpu-both | 200,000 | 2.265 ms | 2.913 ms | 3.61 ms | 1.282 ms | 12.80 |
| gpu-both | 400,000 | 4.556 ms | 5.200 ms | 6.22 ms | 2.666 ms | 25.60 |
| gpu-both | 800,000 | 10.104 ms | 11.584 ms | 12.03 ms | 6.459 ms | 51.20 |
| gpu-both | 1,600,000 | 23.573 ms | 25.215 ms | 28.88 ms | 16.365 ms | 102.40 |
| gpu-both | 2,400,000 | 36.447 ms | 38.424 ms | 39.57 ms | 25.677 ms | 153.60 |
| gpu-both | 4,000,000 | 62.337 ms | 64.661 ms | 65.50 ms | 44.786 ms | 256.00 |
| gpu-read, no corrections | 16,000 | 0.097 ms | 0.192 ms | 8.10 ms | 0.064 ms | 0.26 |
| gpu-read, no corrections | 400,000 | 0.928 ms | 1.286 ms | 4.92 ms | 0.858 ms | 6.40 |
| gpu-read, 60 ticks/s | 16,000 | 1.889 ms | 4.678 ms | 8.39 ms | 0.526 ms | 0.26 |
| gpu-read, 60 ticks/s | 100,000 | 3.357 ms | 6.996 ms | 9.20 ms | 2.130 ms | 1.60 |
| gpu-read, 60 ticks/s | 400,000 | 5.634 ms | 8.156 ms | 9.36 ms | 4.890 ms | 6.40 |
| gpu-read, 60 ticks/s | 800,000 | 2.763 ms | 4.780 ms | 5.37 ms | 1.994 ms | 12.80 |
| gpu-read, 60 ticks/s | 1,600,000 | 4.769 ms | 5.741 ms | 6.69 ms | 4.225 ms | 25.60 |
| gpu-late, 60 ticks/s | 16,000 | 0.476 ms | 2.078 ms | 2.56 ms | 0.527 ms | 0.26 |
| gpu-late, 60 ticks/s | 100,000 | 0.457 ms | 2.159 ms | 6.98 ms | 2.129 ms | 1.60 |
| gpu-late, 60 ticks/s | 400,000 | 0.476 ms | 4.418 ms | 6.27 ms | 4.912 ms | 6.40 |
| gpu-late, 60 ticks/s | 800,000 | 0.469 ms | 2.224 ms | 3.49 ms | 2.003 ms | 12.80 |
| gpu-late, 60 ticks/s | 1,600,000 | 0.470 ms | 3.196 ms | 4.24 ms | 4.436 ms | 25.60 |
| gpu-read, Intel(R) UHD Graphics | 1,000 | 0.208 ms | 0.512 ms | 29.83 ms | 0.096 ms | 0.02 |
| gpu-read, Intel(R) UHD Graphics | 4,000 | 0.317 ms | 0.643 ms | 24.02 ms | 0.173 ms | 0.06 |
| gpu-read, Intel(R) UHD Graphics | 16,000 | 0.630 ms | 0.965 ms | 29.29 ms | 0.435 ms | 0.26 |
| gpu-read, Intel(R) UHD Graphics | 32,000 | 0.993 ms | 1.673 ms | 31.26 ms | 0.761 ms | 0.51 |
| gpu-read, Intel(R) UHD Graphics | 64,000 | 1.857 ms | 3.639 ms | 33.73 ms | 1.445 ms | 1.02 |
| gpu-read, Intel(R) UHD Graphics | 100,000 | 2.722 ms | 6.456 ms | 34.62 ms | 2.218 ms | 1.60 |
| gpu-read, Intel(R) UHD Graphics | 200,000 | 5.077 ms | 19.074 ms | 36.16 ms | 4.403 ms | 3.20 |
| gpu-read, Intel(R) UHD Graphics | 400,000 | 9.866 ms | 28.752 ms | 40.23 ms | 9.105 ms | 6.40 |
| gpu-read, Intel(R) UHD Graphics | 800,000 | 19.225 ms | 49.965 ms | 52.28 ms | 18.432 ms | 12.80 |

- Same final state in every run and every version with the corrections: PASS.
- With the read-back, ahead of 6 threads at p99 before 200,000 agents: PASS (ahead from 32,000 agents on).
- With the read-back, at least 4 times the agents of 6 threads in 4 ms: FAIL (3.16 times).
