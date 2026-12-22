# Track B1f: does it matter that people start work at different hours?

State machine, 10,000 people, 5 seeds, full simulation. Counts, not times: valid on a busy machine. Commit 60eb1da, 2026-12-22T13:58:14. Staggered hours: results/b1d.

| Criterion, on the worst seed | From 7:00 to 9:00 | All at 8:00 |
|---|---:|---:|
| no conflict of reservation, checked at every tick | PASS, 0 ticks | PASS, 0 ticks |
| nobody with a hunger of zero for more than 3 h in a row | PASS, 0 people | PASS, 0 people |
| at least 95 % sleep 6 h or more | PASS, 97.9% | PASS, 96.2% |
| at least 90 % are at work for 80 % of their hours | PASS, 96.8% | FAIL, 62.8% |
| less than 5 % of the waking time blocked on the way | PASS, 0.9% | PASS, 1.9% |
| less than 5 % of the waking time with nothing to do | PASS, 0.2% | PASS, 0.0% |
| at most 1 action given up without cause, per person | PASS, 0.93 | FAIL, 1.40 |
| at least 95 % wash in the day | PASS, 100.0% | PASS, 100.0% |

| Median seed | From 7:00 to 9:00 | All at 8:00 |
|---|---:|---:|
| most people walking at once | 6,016 | 9,885 |
| hours walking | 3.88 | 5.44 |
| share of the waking time blocked | 0.65% | 1.44% |
| share of the hours at work, 10th percentile | 86.0% | 70.4% |
