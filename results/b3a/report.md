# Track B3a: finding the line to say

Commit 6c4a4ac, 2026-12-23T01:16:14, 13th Gen Intel(R) Core(TM) i7-13650HX, CPU load before measuring 3.2 %. One thread, median of 3 run(s), each with other made-up rules of 1 to 8 criteria on 31 facts.

Time to find one line, the slower of two kinds of contexts: at random, or made to fit a rule. Cold: 32 lines in a row after the caches were emptied, as in a tick that did everything else before.

| Rules | Try every rule: warm / cold | Sorted lists: warm / cold | Bits, AVX2: warm / cold | Memory of the bits |
|---:|---:|---:|---:|---:|
| 100 | 486 / 562 ns | 160 / 191 ns | 36 / 81 ns | 6 KB |
| 200 | 1,167 / 1,247 ns | 299 / 344 ns | 40 / 97 ns | 7 KB |
| 1,000 | 6,680 / 6,662 ns | 981 / 1,066 ns | 70 / 172 ns | 31 KB |
| 10,000 | 67,904 / 68,097 ns | 4,617 / 4,731 ns | 203 / 516 ns | 314 KB |

What it would take per tick for 31 lines, the evening of 10,000 people, computed from the cold times, on one thread:

| Rules | Try every rule | Sorted lists | Bits, AVX2 |
|---:|---:|---:|---:|
| 100 | 0.017 ms | 0.006 ms | 0.003 ms |
| 200 | 0.039 ms | 0.011 ms | 0.003 ms |
| 1,000 | 0.207 ms | 0.033 ms | 0.005 ms |
| 10,000 | 2.111 ms | 0.147 ms | 0.016 ms |

| Criterion, fixed before the runs | Result | Detail |
|---|---|---|
| the three ways give the same rule on every context | PASS | the program stops otherwise |
| at most 1 µs per line among 10,000 rules, warm and cold, best way | PASS | 516 ns |
