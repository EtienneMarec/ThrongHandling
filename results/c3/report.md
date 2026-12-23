# Track C3: the same crowd in Unreal's Mass Entity

Commit 6a9362a, 2026-12-23T17:44:11, 13th Gen Intel(R) Core(TM) i7-13650HX. World of steps 1 to 4, 16,000 agents, 300 ticks, fingerprint of the whole state at every tick. Bits, not times: valid on a busy machine.

| Version | Neighbors added | Threads | Seed | First different tick |
|---|---|---:|---:|---:|
| Mass, hash grid | by id | 1 | 1 | none |
| Mass, hash grid | by id | 6 | 1 | none |
| Mass, hash grid, positions copied | by id | 1 | 1 | none |
| Mass, hash grid, positions copied | by id | 6 | 1 | none |
| Mass, sorted grid | by id | 1 | 1 | none |
| Mass, sorted grid | by id | 6 | 1 | none |
| Mass, hash grid | as found | 1 | 1 | 1 |
| Mass, hash grid, positions copied | as found | 1 | 1 | 1 |
| Mass, sorted grid | as found | 1 | 1 | 1 |
| Mass, hash grid | by id | 1 | 2 | none |
| Mass, hash grid | by id | 6 | 2 | none |
| Mass, hash grid, positions copied | by id | 1 | 2 | none |
| Mass, hash grid, positions copied | by id | 6 | 2 | none |
| Mass, sorted grid | by id | 1 | 2 | none |
| Mass, sorted grid | by id | 6 | 2 | none |
| Mass, hash grid | by id | 1 | 3 | none |
| Mass, hash grid | by id | 6 | 3 | none |
| Mass, hash grid, positions copied | by id | 1 | 3 | none |
| Mass, hash grid, positions copied | by id | 6 | 3 | none |
| Mass, sorted grid | by id | 1 | 3 | none |
| Mass, sorted grid | by id | 6 | 3 | none |

- Mass gives the bits of the AVX2 version at every tick, on 1 and 6 threads: PASS.
- Control: without the sort of the neighbors by number, the bits differ: PASS.
