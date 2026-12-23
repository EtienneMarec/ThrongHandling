# Track B5: villages that trade

10 villages of 10,000 people, 100 days, 5 seed(s), the first 10 days not counted. Everybody works eight hours and has three meals. Counts, not times: valid on a busy machine. Commit f0b39a6, 2026-12-23T05:05:13.

| Check | Result | Detail |
|---|---|---|
| 1. coins and goods add up exactly, every hour of every run | PASS | 53,516 checks |
| 2a. every price between a quarter and four times its median | PASS | 0.44 to 2.51 times |
| 2b. the median of the last 20 days within 25% of days 11 to 30, for every price | FAIL | 67 of 300 prices moved more |
| 3. at least 99% of the meals eaten, nobody more than 2 days without | FAIL | 99.975% at worst, at most 7 meals missed in a row |
| 4. with caravans, half the price gap between villages, or less | PASS | 0.33 to 0.47 times the gap without |
| 5. after a bad harvest, bread within 25% of its price before, 20 days later | PASS | -5%, -1%, -1%, -6%, -6% |
| 6. same bits on 1, 2 and 6 threads | PASS |  |
| control: with fixed prices, criterion 3 fails | PASS | 93.7% eaten, 211 missed in a row, 91.4% eaten, 142 missed in a row, 99.9% eaten, 11 missed in a row, 97.7% eaten, 14 missed in a row, 92.0% eaten, 130 missed in a row |
| control: a coin from nowhere is found | PASS | 1 coins from nowhere |
| with the hours of simulated villages: 99% of the meals eaten | PASS | 99.938%, at most 9 missed in a row, 30 days |

![Prices](../figures/b5_prices.png)

| Good | Median price | Lowest | Highest | Moves in the long run, median village | Gap between villages | Without caravans |
|---|---:|---:|---:|---:|---:|---:|
| grain | 692 | x 0.53 | x 2.01 | 23% | 55% | 123% |
| wood | 388 | x 0.51 | x 2.51 | 12% | 55% | 133% |
| ore | 394 | x 0.44 | x 2.30 | 10% | 57% | 140% |
| bread | 1,120 | x 0.51 | x 2.32 | 18% | 46% | 103% |
| tools | 2,263 | x 0.55 | x 1.68 | 8% | 13% | 47% |
| clothes | 2,546 | x 0.53 | x 1.71 | 6% | 15% | 41% |

Lowest and highest: the most extreme day of any village and seed, against the median of that price there. Moves: between the median of days 11 to 30 and of the last 20. Gap: (highest - lowest) / mean of the villages, on the mean price of each over the days counted. Day by day it is 0.57 to 0.74 times the one without caravans: prices also move for a while in each village.

Gini index of the purses at the end: 0.14 to 0.25 (0: everybody has the same).

Bad harvest: during it or in the ten days after, bread in that village reached 1.50, 1.76, 1.55, 1.51, 1.68 times its price of the same day without it.

## With the hours of simulated villages (seed 1, days 11 to 30)

They work and eat when the people of ten villages of track C1 do. The other way does not exist: a meal missed here does not make them hungry there.

| | grain | wood | ore | bread | tools | clothes |
|---|---:|---:|---:|---:|---:|---:|
| Standard day | 815 | 334 | 435 | 1,281 | 2,148 | 2,725 |
| Hours of the simulated villages | 903 | 323 | 403 | 1,419 | 2,131 | 2,705 |
