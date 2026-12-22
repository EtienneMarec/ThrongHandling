# Track B3b: people who tell each other what they saw

10,000 people, utility AI, levels of detail of results/b1g, 5 seed(s), from 4:00 to 6:00 of the next day, with provisional lines. Counts, not times: valid on a busy machine. Commit 668c8fc, 2026-12-22T22:00:52.

The checker never reads the memories: it works out who may know what from the positions, the events and who said what to whom.

| Check | Result | Detail |
|---|---|---|
| no line about something the speaker could not have learned, nor with a wrong source | PASS | 0 of 44,495 lines about an event, 1,302,032 lines in all |
| the checker catches people who know everything | PASS | 38,731 false lines found |
| the checker catches one false memory, and blames nobody else | PASS | 2 false line(s) of that person, 0 of others |
| at every tick, a conversation is between two people using the same object, and nobody is in two | PASS | 0 faults |
| same day with the three ways to find a line, on 2, 4 and 6 threads (seed 1) | PASS |  |
| talking changes nothing to the day: same final state as in results/b1g | PASS |  |
| there is always a line to say | PASS |  |

The last two were added with the code; the others were fixed before it.

| Per day | seed 1 | seed 2 | seed 3 | seed 4 | seed 5 |
|---|---:|---:|---:|---:|---:|
| events | 20 | 19 | 19 | 18 | 19 |
| witnesses of an event, median | 26 | 31 | 24 | 63 | 55 |
| share of the village that may know an event at the end, median | 1.0% | 1.7% | 1.1% | 1.6% | 1.9% |
| the same, for the best known event | 9.3% | 11.1% | 11.9% | 3.2% | 9.2% |
| conversations | 44,065 | 47,299 | 46,675 | 45,049 | 45,499 |
| lines said per person | 24.9 | 26.9 | 26.6 | 25.6 | 25.8 |
| people who had a conversation | 100.0% | 100.0% | 100.0% | 100.0% | 100.0% |
| lines about an event | 3.7% | 3.7% | 3.0% | 2.2% | 4.5% |
| "who told you?" answered | 443 | 417 | 463 | 325 | 798 |
| most lines in a tick | 20 | 19 | 20 | 21 | 22 |
| memories per person at the end | 0.5 | 0.5 | 0.4 | 0.3 | 0.5 |

A sample of the conversations of seed 1: conversations_seed1.txt.
