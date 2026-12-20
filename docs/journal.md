# Journal

What was tried, measured and kept or dropped, with the numbers. Newest last.

## 2026-12-20 — Step 0

### Viewer froze with vsync while covered by other windows (dropped vsync)
With `FLAG_VSYNC_HINT`, the viewer ran about 90 frames and then stopped advancing: the process stayed alive, no
new frame for 18 s, while its window was behind other windows. Without vsync and with `SetTargetFPS(60)`, 120
frames ran in 2 s and the screenshot was written. Kept: no vsync, 60 FPS cap. The viewer is not part of any
measurement, so the cap has no effect on results.

### Tick-time jitter came from a busy machine, not from core migration
First quick sweep of the drift placeholder (1 thread, 256,000 agents, 4 MB of state): median 0.85 ms but p99
3.3–4.3 ms, while the work is identical at every tick. At 16,000 agents (256 KB, fits in L2) the p99 was only
1.4× the median.

- Hypothesis 1, Windows moving the thread between performance and efficient cores: pinned the process with
  `ProcessorAffinity` (1,200 ticks, 2 runs each).

  | Affinity | Median | p95 | p99 |
  |---|---|---|---|
  | free | 0.78–0.79 ms | 1.9–2.2 ms | 2.8–3.5 ms |
  | logical CPU 2 (P-core) | 0.76–0.77 ms | 2.3–2.8 ms | 3.9–4.4 ms |
  | logical CPU 14 (E-core) | 1.00–1.18 ms | 3.8–4.5 ms | 6.5–7.8 ms |

  Pinning to a P-core did not remove the spikes: rejected as the main cause. An E-core is about 1.3–1.5× slower
  at the median, which matters for step 4.
- Per-tick series: slow ticks (> 1.5 ms) are scattered (254 of 1,200, longest run 12 ticks), with no trend
  over time, so neither heating nor a slow drift.
- Hypothesis 2, other programs: another project's long computation was using about 68 % of the whole machine
  (whole-machine CPU load 89–92 %). These programs share the L3 cache and the memory bus with the bench. This
  matches: the jitter only shows when the state leaves L2.

Kept: `run_all.py` measures the CPU load before measuring and refuses above 10 % unless `--allow-busy`, and
results produced with that flag are marked "not a result". Still to do: redo the sweep on an idle machine and
check that the p99/median ratio drops.
