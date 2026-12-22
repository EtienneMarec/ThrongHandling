"""Tick-time statistics, same definitions as src/core/stats.cpp.

Percentiles use the nearest-rank method: the p-th percentile of n sorted samples is the
sample of rank ceil(p/100 * n), 1-based.
"""

from __future__ import annotations

import csv
import math
from dataclasses import dataclass
from pathlib import Path


def percentile_nearest_rank(sorted_values: list[float], percent: float) -> float:
    if not sorted_values:
        raise ValueError("percentile of an empty sample")
    if percent <= 0:
        return sorted_values[0]
    rank = math.ceil(percent / 100.0 * len(sorted_values))
    rank = min(max(rank, 1), len(sorted_values))
    return sorted_values[rank - 1]


@dataclass
class TickStats:
    samples: int
    median_us: float
    p95_us: float
    p99_us: float
    max_us: float


def tick_stats(ns_values: list[int]) -> TickStats:
    s = sorted(ns_values)
    return TickStats(
        samples=len(s),
        median_us=percentile_nearest_rank(s, 50) / 1000.0,
        p95_us=percentile_nearest_rank(s, 95) / 1000.0,
        p99_us=percentile_nearest_rank(s, 99) / 1000.0,
        max_us=s[-1] / 1000.0,
    )


def read_tick_csv(path: Path) -> tuple[list[int], list[str]]:
    """Returns (durations in ns, fingerprints) of a --ticks-csv file."""
    ns, fps = [], []
    with path.open(newline="") as f:
        for row in csv.DictReader(f):
            ns.append(int(row["ns"]))
            fps.append(row["fingerprint"])
    return ns, fps


def disturbed(run_p99s_us: list[float]) -> bool:
    """True if a run of a point that does the same work every time stands out: p99 above 1.5 times the median of
    the runs, and by more than 0.5 ms (below that, one late wake-up is enough)."""
    middle = percentile_nearest_rank(sorted(run_p99s_us), 50)
    return any(p > 1.5 * middle and p - middle > 500.0 for p in run_p99s_us)


def budget_crossing(points: list[tuple[int, float]], budget_us: float) -> tuple[int | None, float | None]:
    """Agents that fit in the budget, from (agents, p99_us) points sorted by agents.

    Returns (largest measured agent count with p99 <= budget, interpolated crossing).
    The crossing interpolates linearly in log-log space between the last point under the
    budget and the first point over it; it is None if no point is over the budget.
    """
    under = [(n, t) for n, t in points if t <= budget_us]
    largest = max((n for n, _ in under), default=None)
    for (n0, t0), (n1, t1) in zip(points, points[1:]):
        if t0 <= budget_us < t1:
            a = (math.log(budget_us) - math.log(t0)) / (math.log(t1) - math.log(t0))
            return largest, math.exp(math.log(n0) + a * (math.log(n1) - math.log(n0)))
    return largest, None
