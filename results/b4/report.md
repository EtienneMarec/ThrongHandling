# Track B4: how far news goes

The conversations of results/b3c for 3 days, from 4:00 to 6:00 after the last one, utility AI, levels of detail of results/b1g, 5 seed(s). Counts, not times: valid on a busy machine. Commit 54ad3aa, 2026-12-23T03:07:07.

Know: saw it or heard of it once, even if forgotten since. Medians over the events of the first day, each followed for 48 hours.

| Check | Result | Detail |
|---|---|---|
| no line about something the speaker could not have learned, detail included | PASS | 0 of 3,617,058 tellings |
| the checker catches a detail that nobody told | PASS | 1 false line(s) |
| without slips, the day of seed 1 is the one of results/b3c, bit for bit | PASS |  |
| with slips, same day on 2, 4 and 6 threads | PASS |  |
| one telling in 20 gets the detail wrong | PASS | 4.99% |

## By size of the village and by number of events

| Setting | Events followed | Saw it | Know after 1 h | 6 h | 24 h | 48 h | Share of the village | 1 event in 10 reaches | Best known | Half of them after | Told to someone who knew |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1,500 people | 322 | 41 | 44 | 65 | 72 | 79 | 5.27% | 652 | 1212 | 7.2 h | 40% |
| 4,000 people | 928 | 42 | 46 | 62 | 74 | 80 | 2.00% | 654 | 1696 | 7.3 h | 31% |
| 10,000 people | 2,319 | 47 | 51 | 64 | 78 | 87 | 0.87% | 597 | 1432 | 7.8 h | 28% |
| 10,000 people, 100 events a day | 468 | 41 | 47 | 80 | 148 | 262 | 2.62% | 1520 | 2619 | 24.3 h | 25% |
| 10,000 people, 20 events a day | 93 | 42 | 58 | 90 | 219 | 778 | 7.78% | 3520 | 4496 | 31.0 h | 30% |

![Reach](../figures/b4_reach.png)

## By kind of event

| Kind, 10,000 people | Events followed | Saw it | Know after 1 h | 6 h | 24 h | 48 h | Share of the village | 1 event in 10 reaches | Best known | Half of them after | Told to someone who knew |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| fight | 158 | 30 | 36 | 48 | 54 | 67 | 0.67% | 452 | 737 | 8.0 h | 31% |
| theft | 161 | 242 | 249 | 332 | 521 | 582 | 5.82% | 909 | 1432 | 8.2 h | 23% |
| quarrel | 558 | 65 | 74 | 96 | 134 | 150 | 1.50% | 504 | 966 | 8.0 h | 32% |
| lost thing | 502 | 12 | 13 | 15 | 17 | 18 | 0.18% | 98 | 208 | 7.5 h | 31% |
| birth | 56 | 56 | 76 | 113 | 169 | 214 | 2.15% | 550 | 1243 | 12.2 h | 32% |
| accident | 299 | 229 | 232 | 307 | 464 | 509 | 5.09% | 940 | 1386 | 8.3 h | 23% |
| song | 585 | 21 | 22 | 28 | 34 | 36 | 0.36% | 259 | 618 | 7.1 h | 45% |

## Does an epidemic model predict it?

Everyone meets everyone; two numbers per kind, tuned on the seeds 101 and 102, and the pace of the tellings hour by hour. It is enough if the median reach after 48 hours is within 20% for every kind, fixed before the runs. **It is enough**: at worst -16% (song).

| Kind | Tells, per hour | Tires, per hour | Measured after 1, 6, 24, 48 h | Model | Error after 48 h |
|---|---:|---:|---|---|---:|
| fight | 0.052 | 0.074 | 36, 48, 54, 67 | 35, 52, 59, 76 | +14% |
| theft | 0.137 | 0.238 | 249, 332, 521, 582 | 256, 349, 519, 539 | -7% |
| quarrel | 0.086 | 0.145 | 74, 96, 134, 150 | 69, 96, 136, 153 | +2% |
| lost thing | 0.036 | 0.147 | 13, 15, 17, 18 | 12, 14, 16, 16 | -12% |
| birth | 0.202 | 0.278 | 76, 113, 169, 214 | 65, 97, 178, 196 | -9% |
| accident | 0.077 | 0.133 | 232, 307, 464, 509 | 233, 305, 450, 503 | -1% |
| song | 0.031 | 0.098 | 22, 28, 34, 36 | 22, 25, 29, 30 | -16% |

## When people get it wrong

One telling in 20 changes the detail, and the listener believes it.

| Mouths before them | People who heard | Right version | If every slip stayed wrong |
|---:|---:|---:|---:|
| 1 | 172,125 | 95.1% | 95.0% |
| 2 | 60,713 | 90.1% | 90.2% |
| 3 | 13,453 | 85.6% | 85.7% |
| 4 | 2,322 | 82.0% | 81.5% |
| 5 | 318 | 78.9% | 77.4% |
| 6 | 52 | 76.9% | 73.5% |
| 7 | 10 | 50.0% | 69.8% |
| 8 | 2 | 50.0% | 66.3% |
