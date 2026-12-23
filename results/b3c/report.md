# Track B3c: relations, and lines written by hand

10,000 people, utility AI, levels of detail of results/b1g, 5 seed(s), from 4:00 to 6:00 of the next day, one event a day for 20 people, 615 texts. Counts, not times: valid on a busy machine. Commit 501bb1b, 2026-12-23T02:16:50.

The checker never reads the memories: it works out who may know what from the positions, the events and who said what to whom.

| Check | Result | Detail |
|---|---|---|
| no line about something the speaker could not have learned, nor with a wrong source | PASS | 0 of 528,917 lines about an event, 1,357,438 lines in all |
| the checker catches people who know everything | PASS | 58,759 false lines found |
| the checker catches one false memory, and blames nobody else | PASS | 2 false line(s) of that person, 0 of others |
| at every tick, a conversation is between two people using the same object, and nobody is in two | PASS | 0 faults |
| same day with the three ways to find a line, on 2, 4 and 6 threads (seed 1) | PASS |  |
| at least 90 % of the people have a conversation in the day | PASS | 100.0% to 100.0% |
| at least 30 % of the lines are about a precise fact | PASS | 38.1% to 40.7% |
| at most 10 % of the lines have a text that the listener heard in the hour before | PASS | 0.2% to 0.3% |
| the eight criteria of B1 still hold: everyone ends the day in the same state as in results/b1g | PASS |  |
| there is always a line to say | PASS |  |

The last one was added with the code. The others were fixed before it, but not the number of events: 20 a day at first, it was raised to 500 after results/b3b, where 2 to 5 % of the lines were about a fact.

| Per day | seed 1 | seed 2 | seed 3 | seed 4 | seed 5 |
|---|---:|---:|---:|---:|---:|
| events | 469 | 465 | 467 | 467 | 454 |
| witnesses of an event, median | 50 | 44 | 47 | 50 | 46 |
| share of the village that may know an event at the end, median | 0.8% | 0.7% | 0.7% | 0.7% | 0.7% |
| the same, for the best known event | 10.0% | 12.3% | 11.5% | 10.1% | 10.7% |
| conversations | 43,285 | 46,538 | 45,987 | 44,261 | 44,740 |
| lines said per person | 26.0 | 28.1 | 27.7 | 26.7 | 26.9 |
| people who had a conversation | 100.0% | 100.0% | 100.0% | 100.0% | 100.0% |
| lines about an event | 38.1% | 40.7% | 39.3% | 38.7% | 38.3% |
| "who told you?" answered | 2,659 | 2,760 | 2,370 | 2,518 | 2,529 |
| lines already heard in the hour | 0.2% | 0.2% | 0.2% | 0.2% | 0.3% |
| the same, or said by the listener | 0.2% | 0.3% | 0.3% | 0.2% | 0.3% |
| the same, whatever the names | 0.4% | 0.6% | 0.5% | 0.4% | 0.6% |
| lines from a rule that fits everything | 2.9% | 2.3% | 2.5% | 2.7% | 2.7% |
| part of the lines that are the text most said | 1.3% | 1.3% | 1.2% | 1.2% | 1.2% |
| texts never said | 31 | 33 | 34 | 28 | 27 |
| most lines in a tick | 19 | 20 | 20 | 20 | 20 |
| memories per person at the end | 7.5 | 8.5 | 8.2 | 7.6 | 7.6 |
| memories lost to make room | 1,521 | 984 | 1,605 | 529 | 579 |
| part of them never told | 1,480 | 932 | 1,520 | 511 | 551 |
| acquaintances per person at the end | 11.1 | 11.0 | 11.0 | 11.1 | 10.9 |
| part of them friends | 3.8 | 3.7 | 3.7 | 3.7 | 3.7 |
| part of them who avoid each other | 0.01 | 0.01 | 0.01 | 0.01 | 0.01 |

Thirty conversations of seed 1, drawn at random: conversations_seed1.txt.
