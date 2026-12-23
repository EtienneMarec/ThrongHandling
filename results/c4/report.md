# Track C4: the same bits on the graphics card

Commit b59764f, 2026-12-23T08:47:14, NVIDIA GeForce RTX 4060 Laptop GPU, against the simd version on 6 threads of 13th Gen Intel(R) Core(TM) i7-13650HX. Fingerprint of every position and velocity compared at each of 600 ticks.

| Version | Agents | Seed | Same bits at every tick | First different tick | Agents that differ then |
|---|---:|---:|---|---:|---:|
| gpu-read | 1,000 | 1 | yes |  | 0 |
| gpu-read | 1,000 | 2 | yes |  | 0 |
| gpu-read | 1,000 | 3 | yes |  | 0 |
| gpu-read | 1,000 | 4 | yes |  | 0 |
| gpu-read | 1,000 | 5 | yes |  | 0 |
| gpu-read | 16,000 | 1 | yes |  | 0 |
| gpu-read | 16,000 | 2 | yes |  | 0 |
| gpu-read | 16,000 | 3 | yes |  | 0 |
| gpu-read | 16,000 | 4 | yes |  | 0 |
| gpu-read | 16,000 | 5 | yes |  | 0 |
| gpu-read | 100,000 | 1 | yes |  | 0 |
| gpu-read | 100,000 | 2 | yes |  | 0 |
| gpu-read | 100,000 | 3 | yes |  | 0 |
| gpu-read | 100,000 | 4 | yes |  | 0 |
| gpu-read | 100,000 | 5 | yes |  | 0 |
| gpu | 16,000 | 1 | yes |  | 0 |
| gpu-late | 16,000 | 1 | yes |  | 0 |
| gpu-both | 16,000 | 1 | yes |  | 0 |
| card's own division and root | 1,000 | 1 | no | 0 | 613 |
| card's own division and root | 16,000 | 1 | no | 0 | 9650 |
| card's own division and root | 100,000 | 1 | no | 0 | 60558 |

- Same bits as the processor: PASS.
- The control, without the corrections, gives other bits: PASS.
