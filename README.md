# ThrongHandling

**How many autonomous agents can live at 60 ticks per second on one laptop, and what does each behavior layer
cost?**

A from-scratch C++20 research project: agents in a top-down 2D city, built one layer at a time, every version measured against
the same budget: **4 ms per tick for all the AI, in 99 % of the ticks**, out of the 16.7 ms of a frame.

[![80,000 agents in one city](results/figures/city.png)](results/figures/throng_30s.mp4)

*Click for the 30-second video: 80,000 agents in one city, then four ways to share a door.*

## Results

![Agents in the budget, version by version](results/figures/agents_in_budget.png)

| Version | What changes | 1 thread | 6 threads |
|---|---|---:|---:|
| Naive | one object per agent, every pair tested | 1,575 | |
| Uniform grid | only the nearby agents are tested | 20,223 | |
| Structure of arrays | agents stored side by side, in the order of the cells | 32,479 | |
| AVX2 | eight at a time | 106,872 | |
| Threads | hand-written job system | 98,684 | 383,770 |
| City | walls, ten destinations, flow fields | 42,841 | 173,345 |
| City, ORCA | agents avoid each other, routes avoid the crowd | 2,535 | 11,967 |
| City, ORCA, levels of detail | less thought far from the camera | 8,743 | 128,926 |

Agents whose p99 tick time is 4 ms, interpolated between the counts measured, at 0.25 agents per m², on an idle Core i7-13650HX
laptop. The first five rows compute the same state **bit for bit** at every tick; so does each version of the city on 1, 2 and 6
threads. Tests check it.

## What came out of it

- **Memory order first, then width.** The grid gives 13 times more agents, contiguous arrays 1.6 times more, AVX2 3.3 times more.
- **Good avoidance is the expensive layer.** ORCA costs about 10 times the simple separation. Alone, it also jams the city at this
  density; with flow fields rebuilt around the crowd it no longer does: half the routes given up, 86 % more arrivals than with
  separation.
- **An agent that nobody sees can ignore the others.** Deciding every 4 ticks beyond 40 m, and following the route without
  avoidance beyond 80 m, fits 10 times more agents. Still avoiding, but every 16 ticks only,
  was worse: 14 % fewer arrivals.
- **The p99 finds what the median hides.** One tick in 15 counted the crowd on a single thread. The median never showed it; sharing
  that work between threads took the last row from 50,654 to 128,926 agents, without changing one bit.

## Limits

- The target set after the naive version was 400,000 agents on 6 threads, without walls. The result is 4 % short.
- With levels of detail, only about 1,250 agents avoid each other at every tick. Against the full simulation, arrivals and useful
  speed drop by 7 % and 6 %. This was measured with 20,000 agents, not at the size of the last row, where routes also react more
  slowly to the crowd.
- 80,000 is the largest count measured under the budget in the last row; the next one, 160,000, is over it (4.55 ms).
- One machine, one kind of city, a camera that does not move.
- Costs are measured on an idle machine. A real game shares its caches and memory with everything else.

## Read more

- [docs/steps.md](docs/steps.md): the steps one by one, with their proof, the budget and the rules of determinism.
- [docs/journal.md](docs/journal.md): what was tried, measured and dropped.
- [docs/measurement.md](docs/measurement.md): how things are measured. Reports and CSV of every step: `results/`.

## Build and run

Requires CMake ≥ 3.25, Visual Studio 2022 (MSVC) and Python 3 with matplotlib; ffmpeg for the video of step 6. The
simulation library has no OS-specific code.

```
cmake --preset vs2022
cmake --build --preset release
ctest --preset release

build/vs2022/bin/Release/throng --agents 1000                                      # viewer, naive version
build/vs2022/bin/Release/throng --impl drift --agents 100000                        # viewer, step 0 placeholder
build/vs2022/bin/Release/throng --headless --impl naive --agents 1000 --ticks 600  # bench: median/p95/p99/max
build/vs2022/bin/Release/throng --headless --impl grid --compare-with naive --agents 2000  # same state?
build/vs2022/bin/Release/throng --impl city-hpa --agents 5000 --destinations 10  # viewer, city with HPA* routes
build/vs2022/bin/Release/throng --headless --nav-bench hpa --agents 160000 --requests 200  # cost of one path request
build/vs2022/bin/Release/throng --impl city-flow-orca-simd --crowd-routes --agents 5000 --threads 4  # viewer, ORCA in the city
python tools/run_all.py                                              # everything, on an idle plugged-in machine
```

### In a web page

The city also runs in a browser, on one thread, with [Emscripten](https://emscripten.org) (7.0.5 tested) and Ninja:

```
emcmake cmake -S . -B build/web -G Ninja -DCMAKE_BUILD_TYPE=Release -DPLATFORM=Web -DTHRONG_BUILD_TESTS=OFF
cmake --build build/web --target throng_web
python -m http.server --directory build/web/bin        # then open http://localhost:8000
```

`tools/web_check.py` checks that WebAssembly computes the same state as the native program, bit for bit. It needs a build
without the viewer that runs in Node:

```
emcmake cmake -S . -B build/web-headless -G Ninja -DCMAKE_BUILD_TYPE=Release -DTHRONG_BUILD_APP=OFF -DTHRONG_BUILD_TESTS=OFF "-DCMAKE_EXE_LINKER_FLAGS=-sALLOW_MEMORY_GROWTH=1 -sNODERAWFS=1 -sSTACK_SIZE=1MB"
cmake --build build/web-headless
python tools/web_check.py
```

## Reference machine

Intel Core i7-13650HX laptop (6 performance + 8 efficient cores, 20 threads, 24 MB L3), 16 GB RAM, Windows 11,
MSVC 19.44, on AC power, Windows power mode "best performance". Each result folder records the machine state
of its run.

## License

MIT. Dependencies: [raylib](https://github.com/raysan5/raylib) 6.2 (zlib, viewer only) and
[doctest](https://github.com/doctest/doctest) 2.5.3 (MIT, tests only). No third-party AI library is used.
