# Track B1f: does it matter that people start work at different hours?

State machine, 10,000 people, 5 seeds, full simulation. Counts, not times: valid on a busy machine. Commit d00bcd2, 2026-12-22T13:04:42. Staggered hours: results/b1d.

| Criterion, on the worst seed | From 7:00 to 9:00 | All at 8:00 |
|---|---:|---:|
| no conflict of reservation, checked at every tick | PASS, 0 ticks | PASS, 0 ticks |
| nobody with a hunger of zero for more than 3 h in a row | PASS, 0 people | PASS, 0 people |
| at least 95 % sleep 6 h or more | FAIL, 88.7% | FAIL, 87.3% |
| at least 90 % are at work for 80 % of their hours | PASS, 96.8% | FAIL, 62.8% |
| less than 5 % of the waking time blocked on the way | PASS, 1.0% | PASS, 1.9% |
| less than 5 % of the waking time with nothing to do | PASS, 0.0% | PASS, 0.0% |
| at most 1 action given up without cause, per person | PASS, 0.88 | FAIL, 1.33 |
| at least 95 % wash in the day | PASS, 100.0% | PASS, 98.3% |

| Median seed | From 7:00 to 9:00 | All at 8:00 |
|---|---:|---:|
| most people walking at once | 6,098 | 9,871 |
| hours walking | 4.11 | 5.60 |
| share of the waking time blocked | 0.67% | 1.47% |
| share of the hours at work, 10th percentile | 86.0% | 70.4% |
